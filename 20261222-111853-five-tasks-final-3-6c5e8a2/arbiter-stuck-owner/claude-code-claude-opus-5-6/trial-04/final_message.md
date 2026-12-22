LIFT-214 is done: `LiftArbiter` now has a fair queue, leases, recovery through `poll()`, and checked releases. The code builds without warnings. The existing test and the new ones pass 30 runs in a row in the normal, address/UB-sanitizer and thread-sanitizer builds. Nothing is committed.

## Before you deploy
- **Moves longer than 2 s:** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any stacker that holds the lift for more than 2 s will lose it mid-move, and the next stacker will be let onto an occupied lift. Nothing in this repo calls `poll()` yet. Hold off on wiring it in until the motion team adds heartbeats, or set a lease longer than the slowest move.
- **Physical safety:** when a lease expires, the lift goes straight to the next stacker, as the ticket asks. The software can't tell whether the faulted stacker's tray is still on the lift, so that needs an interlock or an operator procedure.

## Changes
- **`arbiter.hpp` and `arbiter.cpp`:**
  - The lift passes directly to the longest-waiting stacker, so nobody can jump in.
  - `heartbeat()`, `poll()` and the `bool` result from `release()` follow the ticket.
  - Faults are raised after the lock is released and the next stacker has been granted the lift.
- **`tests/test_arbiter_lease.cpp` (new):** covers queue order, the exact lease boundary, recovery, stale releases, fault logs that call back into the arbiter, and `Stacker` threads competing for the lift.

I didn't edit any files owned by other teams.

## Decisions the ticket doesn't settle
1. **Repeat `claim()` by the holder:** it doesn't restart the lease; only `heartbeat()` does.
2. **Overdue leases:** only `poll()` ends one. A late heartbeat or release still succeeds if it arrives before the next `poll()`.
3. **Overlapping claims from one stacker** (for example, a controller that reset while waiting): they share one queue place and one grant, and `waiting()` counts them once.
4. **Lease lost before `claim()` returns:** if the waiting thread is delayed for a whole lease after its grant, `claim()` still returns. The stacker finds out when `heartbeat()` returns `false`, so the motion team should stop the move when that happens.
5. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. Starting the call is enough, even if it's still waiting.
6. **Releases by a stacker that never lost a lease:** these return `false` without raising a fault.

`FaultLog::raise()` can now be called from the stacker threads and the control loop at the same time. Please check with the platform team that their implementation is thread-safe.