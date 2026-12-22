LIFT-214 is implemented in `LiftArbiter`. It builds without warnings under `-Wall -Wextra`. The existing test and the new one pass 20 runs in a row in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds. I changed no files owned by other teams, and nothing is committed.

**⚠️ Before you deploy:** `Stacker::transfer_tray()` doesn't send heartbeats yet. Once the control loop calls `poll()`, any healthy move longer than 2 s will lose the lift while still using it, and the next stacker will be let on. Until the motion team's heartbeats land, either don't call `poll()` or set a lease longer than the slowest move. Nothing in this repository calls `poll()` yet.

## Changes
- **Order:** blocked claims get the lift in the order they started. `release()` and `poll()` hand it directly to the next stacker, so a new `claim()` can't jump in.
- **Leases and recovery:** I added the lease constructor argument, `heartbeat()` and `poll()` as specified. Faults are raised only after the lock is released and the lift has been handed on.
- **Releases:** `release()` returns `bool`, refuses anyone who isn't the holder, and raises `LIFT_STALE_RELEASE` after a lease expiry.
- **Tests:** `tests/test_arbiter_lease.cpp` covers ordering, the exact lease boundary, recovery, stale releases, faults that call back into the arbiter, and a stress test of expiry races.

## Decisions the ticket doesn't settle
1. **Grant expires before the waiting thread wakes up:** `claim()` doesn't return without the lift. It goes back to waiting in its original place in the queue.
2. **The holder calls `claim()` again:** this doesn't restart the lease; only `heartbeat()` does.
3. **Lease has run out but `poll()` hasn't run yet:** the stacker still holds the lift, so `heartbeat()` renews it and `release()` succeeds without a fault.
4. **Same stacker blocked in `claim()` twice** (for example after a controller reset): one grant satisfies both calls. `waiting()` counts both until then.
5. **Repeated stale releases:** each one raises the fault until that stacker calls `claim()` again. A stacker that never lost the lift through expiry just gets `false`, with no fault.

**Remaining limitation:** stackers are identified only by ID. If one loses the lift, claims it again and gets it, a late `release()` from its earlier move looks valid and will release the new grant. Fixing that would need a token per grant, which means an API change.