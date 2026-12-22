LIFT-214 is implemented in `LiftArbiter`. It builds without warnings, and the existing and new tests pass in the plain, AddressSanitizer/UBSan and ThreadSanitizer builds.

**Don't deploy this before settling one risk.** `Stacker::transfer_tray` sends no heartbeats yet. With `poll()` running, any tray move longer than 2 s loses the lift while the tray is still moving, and the next stacker is granted it, so two stackers could collide. I don't know how long real moves take. Either ship this together with the motion team's heartbeats, or construct the arbiter with a lease safely longer than the slowest move until then. A longer lease also means slower recovery from a fault.

The same applies to a real fault: expiry only shows that the holder went quiet, not that its tray is clear of the lift.

**Changes**
- **Order:** blocked stackers are queued, and the lift is handed directly to the one at the front. A stacker that releases and claims again goes to the back.
- **Leases and recovery:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Releases:** `release()` now returns `bool` and ignores anyone who isn't the holder.
- **Tests:** they're in `tests/test_arbiter_lease.cpp`, with time driven by hand.

`src/stacker.cpp` and the other teams' files are unchanged. Nothing in this repository calls `poll()`, so check that the 100 ms control loop does, or a faulted stacker will still block the line.

**Decisions the ticket doesn't settle**
1. **Expired but not yet polled:** the holder still has the lift, so `heartbeat()` renews it and `release()` succeeds.
2. **Claiming again while holding:** this doesn't restart the lease, as only `heartbeat()` does. A lease that has already run out can still be taken at the next `poll()`, just after `claim()` returns.
3. **Lease runs out before `claim()` has returned:** this needs a waiting thread to be delayed longer than the lease. The fault is still raised, but that call goes back to the front of the queue, so `claim()` doesn't return after losing the lift this way. If nobody else is waiting, it gets the lift again at once.
4. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
5. **A move that throws:** `transfer_tray` never reaches `release()`, so the lift stays held until the lease expires. That's something for the motion team to look at.

The changes are uncommitted on a new branch, `lift-214-fifo-lease`.