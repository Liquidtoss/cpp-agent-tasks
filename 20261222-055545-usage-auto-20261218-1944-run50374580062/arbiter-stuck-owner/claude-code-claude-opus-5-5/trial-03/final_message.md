I've changed `LiftArbiter` to serve stackers first come, first served and to use leases with recovery. It builds with no warnings and both tests pass: the existing `test_arbiter_basic` and my new `test_arbiter_lease`. They also pass under the ThreadSanitizer and AddressSanitizer builds. I didn't touch any file owned by another team, and nothing is committed.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` call gets a numbered ticket and joins a queue. When the lift is freed, it goes straight to the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of stackers already waiting. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases (report 2):** the constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. A lease starts when the lift is granted.
- **Recovery:** `poll()` only takes the arbiter's own lock for a moment and never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, grants it to the next waiting stacker, then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker.
- **Stale releases (report 3):** `release()` returns `bool` and only frees the lift if the caller holds it. A wrong release leaves the grant unchanged. If the caller lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Both faults are raised after the lock is released, as `CONTRIBUTING.md` requires. `waiting()` returns the length of the queue.

**`tests/test_arbiter_lease.cpp`** (new) uses a fake clock and a fault log that calls back into the arbiter from `raise()`. It covers:
- service in claim order, and no queue-jumping by a stacker that reclaims;
- a holder claiming again;
- `heartbeat` results, and the exactly-`lease` versus `lease` + 1 ns boundary;
- handover to the next waiter on expiry, and the new holder's lease starting at its grant;
- stale and non-stale wrong releases;
- four `Stacker`s using the unchanged motion code concurrently without overlapping.

## Before the line runs this
`src/stacker.cpp` doesn't send heartbeats yet. Once the control loop starts calling `poll()`, any transfer longer than the lease (2 s by default) will have the lift taken away during the move and raise `LIFT_LEASE_EXPIRED`. Its `release()` then raises `LIFT_STALE_RELEASE`. Don't call `poll()` on the machine until the motion team's heartbeats are in, or pass a longer lease until then.

## Decisions the ticket doesn't settle
1. **Claiming again doesn't restart the lease.** Only `heartbeat()` does, so a confused controller can't keep the lift just by calling `claim()`.
2. **Claiming again doesn't stack.** One `release()` frees the lift, however many times the holder called `claim()`.
3. **Expiry happens only in `poll()`.** A holder whose lease ran out but who hasn't been polled yet still holds the lift, and its `heartbeat()` succeeds and restarts the lease.
4. **A stale release raises the fault every time it's repeated,** until that stacker calls `claim()` again. A wrong release by a stacker that never lost the lift to expiry returns `false` with no fault.
5. **`waiting()` drops as soon as a stacker is granted the lift,** even if its thread hasn't woken up yet.
6. **A negative lease makes the constructor throw `std::invalid_argument`.** A zero lease is allowed; it expires at the first poll after any time has passed.
7. **Fault message wording** is `stacker N lost the lift: lease expired without heartbeat` and `stacker N released the lift after its lease expired`.
8. **Blocked claims have no shutdown or cancel path.** Destroying the arbiter while stackers are blocked in `claim()` is still undefined, as it was before.