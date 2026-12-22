`LiftArbiter` now grants the lift first come, first served, holds it on a lease, takes it back in `poll()` and refuses stale releases. The existing and new tests pass 200 times in a row in normal, AddressSanitizer/UBSan and ThreadSanitizer builds. Nothing is committed.

**Before you deploy:** `Stacker::transfer_tray` sends no heartbeats yet. Once the control loop calls `poll()`, **any tray move longer than 2 s loses the lift while still moving**, and a waiting stacker is then granted it. That risks a collision. Either hold back the `poll()` call until the motion team's heartbeats are in, or construct the arbiter with a lease safely longer than the slowest move.

**Changes**
- **Queue:** waiting stackers are served in the order they called `claim()`, and `release()` hands the lift straight to the next one.
- **Leases and recovery:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Stale releases:** `release()` returns `bool` and only the holder can release, which fixes the third field report.
- **Files:** the changes are in `arbiter.hpp`, `arbiter.cpp`, a new `tests/test_arbiter_lease.cpp` and one README paragraph. No other team's files were edited.

**Decisions the ticket doesn't settle**
1. **Lease lapsed but not yet polled:** the stacker still holds the lift until `poll()` runs. `heartbeat()` renews it and `release()` succeeds without a fault.
2. **Repeated `claim()` by the holder:** it doesn't restart the lease; only `heartbeat()` does.
3. **Lease expires before a waiting `claim()` wakes up:** `claim()` doesn't return without the lift. It goes back to the front of the queue, or takes the lift at once if it's free. The expiry fault is still raised. The new tests don't cover this because it depends on thread timing; a temporary stress test under ThreadSanitizer hit it 19,992 times in 20,000 runs with no failed re-grants.
4. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
5. **Same ID waiting twice:** if two threads are blocked in `claim()` with one ID, they're queued separately. I assumed each stacker claims from one thread.

**Still open**
- The control loop isn't in this repository, so someone needs to add the `poll()` call there. Without it, a faulted stacker still blocks everyone.
- Taking the lift away only changes the arbiter's records; it doesn't stop any motion. It's worth asking the motion team to stop moving when `heartbeat()` returns `false`.