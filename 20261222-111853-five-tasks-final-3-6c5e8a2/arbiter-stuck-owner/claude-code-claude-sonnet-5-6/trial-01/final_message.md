I made the three fixes in `LiftArbiter`. The build shows no warnings, and both the existing test and the new tests passed 20 repeated runs in the plain, AddressSanitizer/UBSan and ThreadSanitizer builds.

**Before this goes on the machine:** `Stacker::transfer_tray` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than 2 s loses the lift **while the stacker is still moving**, and the next stacker is granted it. That could put two stackers on the lift at once. Until the motion team adds heartbeats, either pass a lease safely longer than the slowest move or don't enable `poll()`. The catch with a longer lease is that recovery from a real fault takes just as long.

**Changes**
- **Ordering:** waiting stackers are now queued, and the lift passes directly to the one at the front, so a new `claim()` can't jump ahead.
- **Leases and recovery:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Stale releases:** `release()` now returns `bool`, ignores callers that don't hold the lift, and raises `LIFT_STALE_RELEASE` as you described.
- **Tests:** they're in a new file, `tests/test_arbiter_lease.cpp`.

I didn't edit any file owned by another team. The control loop isn't in this repository, so the `poll()` call still needs to be added there.

**Decisions the ticket doesn't settle**
1. **Expired but not yet polled:** the stacker still holds the lift until `poll()` runs. `heartbeat()` renews it and `release()` succeeds with no fault.
2. **Repeat `claim()` by the holder:** it doesn't restart the lease. A controller that resets and claims again close to expiry can lose the lift soon after, unless it sends a heartbeat.
3. **Repeated stale releases:** each one raises the fault again until that stacker calls `claim()`.
4. **Duplicate waiting calls:** if two `claim()` calls for the same stacker are blocked, both return when it gets the lift, and one `release()` frees it.
5. **Fault messages:** they read "Lift lease expired for stacker N" and "Stacker N released the lift after its lease expired".

**One remaining limit:** the arbiter identifies callers only by stacker ID. If a stacker loses the lift, claims it again, and a leftover `release()` from the earlier move then arrives, it will be accepted. Preventing that would need a per-grant token, which means changing the calls in the motion team's code.