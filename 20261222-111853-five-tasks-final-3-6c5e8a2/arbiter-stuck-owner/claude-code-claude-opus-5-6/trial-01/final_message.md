`LiftArbiter` now grants the lift first come, first served, and recovers it by lease when a stacker faults. It also refuses releases from stackers that don't hold it. The code builds without warnings, and the existing and new tests passed 20 runs in a row in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds. Nothing is committed.

**⚠️ Before you deploy**
- **Moves longer than 2 s:** `Stacker` doesn't send heartbeats yet. With the default lease, any `transfer_tray()` move over 2 s will lose the lift mid-move, and another stacker will be given it while the first is still moving. Until the motion team adds heartbeats, set a lease longer than the slowest move.
- **`poll()` isn't called yet:** the control loop isn't in this repository, so its owner needs to add the call. Without it, a faulted stacker still blocks the line.

**Changes**
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - Blocked claims wait in a queue, and `release()` or `poll()` hands the lift directly to the next one, so nobody can jump in.
  - I added the lease parameter, `heartbeat()` and `poll()`, and `release()` now returns `bool`.
  - Faults are raised only after the lock is released.
- **`tests/test_arbiter_lease.cpp` (new):** covers ordering, lease limits, recovery, stale releases, fault callbacks into the arbiter, and several stackers competing at once.
- **`README.md`:** one line on the heartbeat and `poll()` requirements.

No files owned by other teams were touched.

**Decisions the ticket doesn't settle**
1. **Claiming again while holding the lift doesn't restart the lease.** Only a grant or a heartbeat does. A stacker that resets and claims again must still send a heartbeat before the original lease runs out.
2. **A late heartbeat still counts.** If the lease has run out but `poll()` hasn't acted yet, the stacker still holds the lift, so `heartbeat()` succeeds. A late `release()` also succeeds, with no fault.
3. **Several blocked claims from one stacker are all granted together.** This can happen if its controller resets while waiting. Otherwise a leftover claim would later take the lift for nobody. `waiting()` counts each blocked call.
4. **Repeated stale releases each raise a fault** until that stacker claims again. A release from a stacker that never lost the lift through expiry returns `false` with no fault.
5. **`claim()` can return after the lease has already expired.** This happens only if the waiting thread takes longer than a full lease to wake up. It doesn't rejoin the queue, so the stacker should check that `heartbeat()` returns `true` before and during motion, and stop if it returns `false`.