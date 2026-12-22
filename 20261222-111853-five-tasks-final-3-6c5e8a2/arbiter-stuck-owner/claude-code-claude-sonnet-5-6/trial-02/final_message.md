The three field problems are fixed in `LiftArbiter`. The build shows no warnings, and both the existing test and the new ones passed 200 repeated runs each in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds.

**Check this before deploying.** `Stacker` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than 2 s loses the lift **while the stacker is still moving**, and the next stacker is granted it. That could mean a collision. Until the motion team adds heartbeats, pass a lease safely longer than the longest possible move, or don't enable `poll()`. A longer lease also means slower recovery after a fault.

**Changes**
- **Order:** blocked stackers now queue, and the lift passes straight to the one that has waited longest, so a releasing stacker can't jump back ahead.
- **Leases and recovery:** I added the lease constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is dropped.
- **Stale releases:** `release()` now returns `bool` and ignores anyone who isn't the holder.
- **Tests:** they're in `tests/test_arbiter_lease.cpp`. One shows that an unchanged `Stacker` loses the lift on a long move.

`src/stacker.cpp` and the other teams' files are unchanged. The control loop isn't in this repository, so the `poll()` call still has to be added there.

**Decisions the ticket didn't settle**
1. **Late heartbeat or release:** if the lease has run out but `poll()` hasn't run yet, the holder still has the lift. `heartbeat()` renews it and `release()` succeeds.
2. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
3. **Same stacker blocked twice:** if two `claim()` calls for one ID are waiting, both return when that ID is granted the lift.
4. **Claim by the holder:** it doesn't restart the lease. A controller that resets and re-claims just before expiry could lose the lift moments later unless it sends a heartbeat.

**One limit of the design:** the arbiter identifies callers only by stacker ID. If a stacker loses the lift, claims it again and gets it, a delayed `release()` left over from the earlier grant would be accepted. Preventing that would need a per-grant token, which means changing the calls the motion team uses.