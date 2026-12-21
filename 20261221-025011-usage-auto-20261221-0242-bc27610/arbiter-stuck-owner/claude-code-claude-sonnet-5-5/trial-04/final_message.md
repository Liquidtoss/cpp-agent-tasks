The arbiter changes are finished. The build and both test files pass, including a ThreadSanitizer build. I deleted the build directories afterwards, and nothing is committed.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:** `LiftArbiter` now has the new constructor, `heartbeat()` and `poll()`, and `release()` returns `bool`.
- **First come, first served:** blocked `claim()` calls join a FIFO queue, and each waits on its own ticket. Handing the lift on happens directly in `release()` and `poll()`, so a stacker that releases can't grab the lift again ahead of the queue. `claim()` by the current holder returns immediately. `waiting()` counts the queued stackers.
- **Leases:** a lease starts when the lift is granted, and `heartbeat()` restarts it for the holder. `poll()` expires the lease only when more than `lease` has passed. It never blocks. It raises `LIFT_LEASE_EXPIRED`, naming the stacker, and grants the lift to the next waiter.
- **Stale releases:** `release()` returns `false` for anyone who isn't the holder and leaves the grant alone. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp` (new):** uses a fake clock and a recording fault log. It covers FIFO order, re-claim by the holder, the exact-`lease` boundary, heartbeat, expiry handing the lift to the next waiter, stale release, and release by a stranger.

I didn't touch `src/stacker.cpp` or any other file `CONTRIBUTING.md` lists as owned by another team.

## Decisions the ticket doesn't settle
- **Stackers that don't heartbeat:** the motion team's `Stacker` doesn't call `heartbeat()` yet. Any `move()` that runs longer than the 2 s default lease will lose the lift to `poll()` once `poll()` is wired into the control loop. They need to add heartbeats first, or the lease needs to be longer for now.
- **Heartbeat after expiry:** a heartbeat arriving after the lease has run out but before `poll()` runs still succeeds, because the stacker still holds the lift.
- **Stale marker lifetime:** the "lost the lift through expiry" marker stays until that stacker calls `claim()`. Repeated stale `release()` calls each raise `LIFT_STALE_RELEASE`.
- **Duplicate claims:** two threads calling `claim()` with the same ID are queued as separate entries. The ticket system handles this safely, but it isn't a supported use.