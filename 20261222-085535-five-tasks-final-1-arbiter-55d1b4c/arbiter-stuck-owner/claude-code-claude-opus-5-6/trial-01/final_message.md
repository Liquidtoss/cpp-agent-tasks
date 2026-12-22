LIFT-214 is done: `LiftArbiter` now grants the lift first come, first served, with leases, recovery through `poll()`, and checked releases. It builds without warnings. The existing test and the new one each passed 30 runs in a row in the normal, address/UB sanitizer and thread sanitizer builds. Nothing is committed.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - Waiting stackers sit in an explicit queue. `release()` and `poll()` hand the lift straight to the oldest one, so a new claim can't jump in.
  - Faults are raised after the lock is released and after the lift has been handed over.
- **`tests/test_arbiter_lease.cpp` (new):** covers queue order, the exact lease boundary, heartbeats, recovery, stale releases and a multi-threaded run. Its fault log calls back into the arbiter, to catch any fault raised under the lock.
- **`README.md`:** describes leases and the two fault codes.

No files owned by other teams were touched.

## Before you deploy
- **Moves longer than 2 s will lose the lift.** `src/stacker.cpp` doesn't send heartbeats yet. Once `poll()` is running, any `move()` that takes longer than the lease is treated as a fault, and the next stacker gets the lift while the first is still moving. Until heartbeats are in, pass a lease longer than the slowest move.
- **The control loop must call `poll()`.** That loop isn't in this repository, and without the call there is no recovery.

## Decisions the ticket doesn't settle
1. **Repeated claim by the holder:** this doesn't restart the lease; only `heartbeat()` does. A stacker that resets and claims again gets only the time left on its old lease.
2. **Same stacker blocked in `claim()` twice** (for example, after a reset): one grant satisfies both calls. Until then, `waiting()` counts each call.
3. **Lease expires before the waiting thread wakes up:** the lease starts at the grant, so `claim()` can return after the lift is already lost. I let it return rather than queue again; `heartbeat()` returns `false` in that case. The current stacker code doesn't check this.
4. **Late heartbeat:** if the lease has run out but `poll()` hasn't acted yet, a heartbeat still succeeds and renews it. A release also still succeeds.
5. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. The flag clears when `claim()` starts, not when the lift is granted.
6. **Release by a stacker that never held the lift, or a double release:** returns `false` with no fault.