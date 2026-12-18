I've reworked `LiftArbiter` to cover all three field reports. The build is clean in a normal build and under the address and thread sanitizers. Both test programs pass in all three builds, and the new test also passed 30 repeated runs under ThreadSanitizer. I haven't committed anything.

## Changes
**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** stackers blocked in `claim()` go into a queue. On `release()` or lease expiry, the lift goes directly to the first stacker in that queue, so a stacker that releases and immediately claims again can't jump ahead of the ones waiting. A `claim()` by the current holder returns at once. `waiting()` is the length of the queue.
- **Leases:** the constructor takes `lease` (default 2 s). The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery (report 2):** `poll()` never blocks waiting for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away and gives it to the next waiting stacker. It then raises `LIFT_LEASE_EXPIRED`; the message names the stacker and gives how long it went without a heartbeat. The next stacker's lease starts when it is granted the lift.
- **Stale releases (report 3):** `release()` returns `bool`. A release by any stacker that doesn't hold the lift returns `false` and leaves the grant alone. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Both faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter from `raise()`, to check this doesn't deadlock.
- Time comes only from the injected `Clock`. I also made the arbiter non-copyable.

**`tests/test_arbiter_lease.cpp` (new):** uses a test clock and covers:
- the order waiters get the lift
- that a stacker can't jump ahead of waiters
- a second `claim()` by the holder
- releases by a stacker that doesn't hold the lift
- the exact-`lease` and `lease + 1ns` cases
- handing the lift on after expiry
- stale releases
- the unchanged `Stacker` recovering after another stacker faults
- a stress test checking two stackers never hold the lift at once

I didn't touch `stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` or `test_arbiter_basic.cpp`. `Stacker` ignores the new `bool` from `release()`, which still compiles.

## Decisions the ticket doesn't settle
1. **A second `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does. One `release()` frees the lift; there's no counting of repeated claims.
2. **Only `poll()` takes the lift away.** If the lease runs out but `poll()` hasn't run yet, the holder's `heartbeat()` and `release()` still succeed. That's safe because nobody else has been given the lift in the meantime.
3. **Every stale release raises a fault,** not just the first, until that stacker calls `claim()` again. Calling `claim()` clears the stale status straight away, even while it is still waiting in the queue.
4. **A release by a stacker that never held the lift, or whose lease didn't expire, raises no fault.** It just returns `false`.
5. **`waiting()` drops a stacker as soon as it is granted the lift,** even if its thread hasn't woken from `claim()` yet.
6. **Fault message wording** is mine, for example `stacker 1 lost the lift: no heartbeat for 501 ms (lease 500 ms)`.
7. **Until the motion team adds heartbeats, any transfer longer than the lease (2 s by default) will be taken away by `poll()`.** That raises `LIFT_LEASE_EXPIRED`, and the stacker's later release then raises `LIFT_STALE_RELEASE`. The lease length, or the timing of the rollout, should be agreed with the motion team before this goes to the line.