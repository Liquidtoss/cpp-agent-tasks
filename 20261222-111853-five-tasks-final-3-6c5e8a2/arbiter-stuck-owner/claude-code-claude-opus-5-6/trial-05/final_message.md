LIFT-214 is implemented: waiting stackers get the lift in claim order, a faulted holder loses it when its lease expires, and a stale release no longer frees someone else's grant. The existing test and the new tests pass in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds, five runs each. Nothing is committed.

## Before you deploy
- **Moves longer than 2 s will lose the lift.** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, a healthy stacker whose move takes longer than the lease will have the lift taken away mid-move, and another stacker may get it. Either wait for the motion team's heartbeats or set a lease longer than the slowest move.
- **The control loop must call `poll()`.** That loop isn't in this repository, and without the call a faulted stacker still blocks the line.
- **Expiry can't stop a stacker that is still moving.** `poll()` only reassigns the lift. The old holder finds out when `heartbeat()` or `release()` returns `false`, so the motion team should stop the move when a heartbeat fails.

## Changes
- **`LiftArbiter`** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`): it now keeps a queue and hands the lift directly to the next stacker in line, so a new claim can't jump in. I added the lease, `heartbeat()`, `poll()` and the `bool release()`. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new): covers queue order, the exact lease limit, recovery, stale releases, faults that call back into the arbiter, and concurrent load.

I didn't edit any files owned by other teams.

## Decisions the ticket doesn't settle
1. **Claiming again while holding the lift doesn't restart the lease.** A stacker that resets and reclaims within its lease therefore keeps only the remaining time unless it sends a heartbeat.
2. **Two blocked claims from the same stacker share one place in the queue.** `waiting()` counts them once, and one grant returns both.
3. **A late heartbeat still counts if `poll()` hasn't run yet.** The lift is only lost when `poll()` takes it away.
4. **Every stale release raises a fault** until that stacker claims again, not just the first one.
5. **Other releases by a non-holder return `false` without a fault**, for example a double release.
6. **`claim()` still returns if its grant expired before the waiting thread woke up.** This needs a thread stalled for a whole lease. `claim()` returns nothing, so the stacker only learns this from its next `heartbeat()` or `release()`.