`LiftArbiter` now serves claims first come, first served, uses leases, recovers from a faulted holder and rejects stale releases. The build is clean and both test executables pass under AddressSanitizer/UBSan and under ThreadSanitizer. I didn't run a plain build without a sanitizer.

## Changes
- **Files:** I changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`. The new tests are in `tests/test_arbiter_lease.cpp`. I didn't edit `src/stacker.cpp` or any other file `CONTRIBUTING.md` assigns to another team. `Stacker` still compiles and works unchanged.
- **Queue:** `claim()` puts blocked stackers in a FIFO queue and each one waits on its own grant flag, so the order is exact.
- **`claim()` by the holder:** it returns immediately and leaves the grant alone.
- **Leases and `poll()`:** the constructor takes `lease`, defaulting to 2 s, and `heartbeat(id)` restarts the lease for the holder only. The lease starts at the grant. `poll()` takes the lift away when more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with a message that names the stacker, and grants the lift to the next waiter. `poll()` never blocks, and faults are raised outside the lock.
- **`release()`:** it now returns `bool`. A release by a non-holder returns `false` and leaves the grant alone. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`waiting()`:** it returns the queue length.
- **Tests:** they use a manual clock. They cover FIFO order with four waiters, re-claim by the holder, the exactly-`lease` boundary, heartbeat, expiry hand-off, both fault codes, and the case where a stacker that re-claims no longer gets a stale-release fault.

## Decisions the ticket doesn't settle
1. **Re-claim and the lease:** a repeated `claim()` by the holder doesn't restart its lease. Only `heartbeat()` does.
2. **Expiry marker:** after expiry, the "lost the lift" marker stays until that stacker calls `claim()`. Every stale `release()` before then raises `LIFT_STALE_RELEASE`, not just the first.
3. **Stale release by an unknown stacker:** a `release()` by a stacker that never held the lift, or that is only queued, returns `false` and raises no fault.
4. **Motion longer than the lease:** `Stacker::transfer_tray` doesn't send heartbeats yet. Any move that holds the lift for more than 2 s will lose the lift until the motion team adds heartbeats. The lift is then regranted while the stacker is still moving, and its `release()` raises `LIFT_STALE_RELEASE`.
5. **Waiter overtaken by expiry:** a waiter that is granted the lift and then has it expire before its thread wakes still returns from `claim()`. The lift is already lost by then, and its `release()` is reported as stale.