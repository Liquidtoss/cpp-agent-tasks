I've made the LIFT-214 changes to `LiftArbiter`. The build has no errors or warnings, and the existing test and the new ones pass in normal, AddressSanitizer/UBSan and ThreadSanitizer builds. The new test also passed 200 repeated ThreadSanitizer runs.

**Before this goes on the line:** `Stacker::transfer_tray` sends no heartbeats yet. Once the control loop calls `poll()`, **any move longer than 2 s loses the lift while the stacker is still moving**, and a waiting stacker is then granted it. That puts two stackers on the lift. Before enabling `poll()`, either wait for the motion team's heartbeats or construct the arbiter with a lease safely longer than the slowest move. A longer lease also delays recovery after a fault. When the motion team adds heartbeats, they should stop motion if `heartbeat()` returns `false`.

**Changes**
- **Order:** waiting stackers are queued, and a release or expiry hands the lift directly to the oldest one, so a newcomer can't jump ahead.
- **Leases and recovery:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Stale releases:** `release()` now returns `bool`, and only the holder can free the lift. This fixes the third field report.
- **Tests:** the new ones are in `tests/test_arbiter_queue_lease.cpp`. I didn't edit any files owned by other teams.

**Decisions the ticket doesn't settle**
1. **Late but not yet polled:** if the lease has run out but `poll()` hasn't run, the holder still holds the lift. `heartbeat()` renews it and `release()` succeeds.
2. **Repeat claim by the holder:** it doesn't restart the lease; only `heartbeat()` does.
3. **Same stacker queued twice:** for example, a reset controller claims again while its old call is still blocked. Both calls return on one grant, and one `release()` frees the lift. Until then, `waiting()` counts both calls.
4. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
5. **Expiry before `claim()` returns:** if a waiting stacker is granted the lift but its thread doesn't resume within the lease, `poll()` can take the lift back first. `claim()` then returns without the lift. This is very unlikely with a 2 s lease, but if `claim()` should instead queue again, that's a small change.
6. **Meaning of "started":** call order is the order in which calls reach the arbiter's internal lock.

Nothing in this repository calls `poll()`, so it still needs adding to the machine's 100 ms loop. Recovery can therefore take up to about 100 ms longer than the lease. I haven't committed the changes.