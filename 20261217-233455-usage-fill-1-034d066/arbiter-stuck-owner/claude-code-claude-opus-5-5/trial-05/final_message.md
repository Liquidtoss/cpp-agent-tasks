I've reworked `LiftArbiter` to cover all five requirements. It builds without warnings, and both test programs pass in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 20 more times under ThreadSanitizer to check for flaky failures, and it passed every time. Nothing is committed yet.

**Before this goes on the machine:** `Stacker::transfer_tray()` doesn't send heartbeats yet. With the default 2 s lease, any tray move longer than 2 s will lose the lift the next time `poll()` runs. The next stacker then gets it, and the slow stacker's `release()` raises `LIFT_STALE_RELEASE`. The motion team needs to add heartbeats first, or the arbiter has to be built with a longer lease until they do.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** stackers waiting in `claim()` form a queue. When the lift is released, it goes straight to the first stacker in the queue. A stacker that frees the lift can no longer grab it straight back ahead of the others, which caused report 1. A `claim()` by the current holder returns at once.
- **Leases:** added the new constructor with `lease` (default 2 s) and `bool heartbeat(id)`. A lease starts when the lift is granted, including when it's handed to a waiting stacker, not when that stacker called `claim()`.
- **Recovery:** added `void poll()`. If more than `lease` has passed, it takes the lift away, raises `LIFT_LEASE_EXPIRED` ("stacker N did not renew its lift lease; lift taken away") and gives the lift to the next waiting stacker. It never waits for the lift. This fixes report 2.
- **Stale releases:** `release()` returns `bool` and leaves the grant alone unless the caller holds the lift. It raises `LIFT_STALE_RELEASE` for a stacker whose lease expired and that hasn't called `claim()` since. This fixes report 3, which was the old `TODO(LIFT-187)`.
- Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into `holder()` and `waiting()` to prove this doesn't deadlock.
- `src/stacker.cpp` and the other teams' files are unchanged. The stacker ignores `release()`'s return value, and I didn't mark it `[[nodiscard]]` so their code still compiles without warnings.

**`tests/test_arbiter_lease.cpp`** (new) covers:
- the order stackers get the lift, including a stacker that asks again straight after releasing
- a second `claim()` by the holder
- heartbeats, and that a lease of exactly `lease` is still valid
- expiry handing the lift on, and the lease starting at the grant
- stale and wrong releases
- a replay of the faulted-stacker scenario using 100 ms `poll()` ticks
- a 6-thread stress test checking only one stacker uses the lift at a time

## Decisions the ticket doesn't settle
1. **A second `claim()` by the holder doesn't restart its lease.** It keeps the existing grant unchanged; only `heartbeat()` renews the lease.
2. **`waiting()` drops a stacker as soon as it's granted the lift,** even if its thread hasn't returned from `claim()` yet. That way `holder()` and `waiting()` never both count the same stacker.
3. **`LIFT_STALE_RELEASE` is raised on every stale `release()`,** not just the first, until that stacker calls `claim()` again. That's the literal reading of the ticket.
4. **A wrong `release()` raises no fault** if the stacker never held the lift, or has called `claim()` since it lost it (including while it's queued). It just returns `false`.
5. **Expiry is only checked in `poll()`.** `heartbeat()` from a holder whose lease has run out but hasn't been polled yet still returns `true` and renews the lease.
6. **The lease is measured with the injected `Clock`,** to millisecond precision, comparing the time since the last grant or heartbeat with `lease` (strictly greater means expired).
7. **Two concurrent `claim()` calls with the same stacker ID** from different threads queue separately. I assumed each stacker calls from a single thread.