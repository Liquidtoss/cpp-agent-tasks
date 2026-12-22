I made the `LiftArbiter` changes for LIFT-214. The code builds with no warnings, and the existing test and new tests passed 50 repeated runs each in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds.

**Check this before deploying:** `Stacker::transfer_tray` sends no heartbeats yet. Once `poll()` is running, any move longer than 2 s loses the lift **while it is still moving**, and a waiting stacker is granted it, so two stackers could be on the lift at once. A test confirms that an overrunning move raises both new faults, though it has no second stacker waiting. Until the motion team adds heartbeats, either don't call `poll()` from the control loop, or pass a lease safely longer than the slowest move.

**Changes**
- **Order:** waiting stackers are queued, and the lift passes directly to the oldest one on release or expiry.
- **Leases:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. `poll()` raises `LIFT_LEASE_EXPIRED` outside the lock and never waits for the lift.
- **Releases:** `release()` now ignores anyone but the holder, and raises `LIFT_STALE_RELEASE` for a stacker whose lease expired.
- **Tests:** they're in `tests/test_arbiter_lease.cpp`. I didn't edit any files owned by other teams.

`src/stacker.cpp` compiles and works unchanged. The repository doesn't contain the control loop, so the `poll()` call still needs to be added there.

**Decisions the ticket doesn't settle**
1. **Re-claim by the holder:** it doesn't restart the lease. A controller that resets and claims again keeps only the time left on the old grant.
2. **Late heartbeat:** if the lease has run out but `poll()` hasn't run yet, `heartbeat()` still succeeds and renews it.
3. **Expiry before `claim()` returns:** if a grant expires before the waiting thread wakes, that stacker goes to the back of the queue, so `claim()` doesn't return without the lift. The expiry fault is still raised.
4. **Two blocked `claim()` calls with the same ID:** they share one place in the queue, count once in `waiting()`, both return on the grant, and one `release()` frees the lift.
5. **Repeated stale releases:** each one raises the fault until that stacker calls `claim()` again.

**A limit of this interface:** `release()` identifies only the stacker, not a particular grant. If a stacker expires, claims again and gets the lift, a leftover `release()` from its old cycle would release the new grant. Preventing that needs a grant token, which would change the calls the motion team uses.