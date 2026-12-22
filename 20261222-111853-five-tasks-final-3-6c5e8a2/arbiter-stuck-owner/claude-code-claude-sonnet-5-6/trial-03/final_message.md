`LiftArbiter` now grants the lift first come, first served, expires leases through `poll()`, and refuses stale releases. The code builds, and the existing test and the new ones passed 300 repeated runs each in the plain, AddressSanitizer and ThreadSanitizer builds.

**Check this before deploying.** `Stacker::transfer_tray` doesn't send heartbeats yet. Once `poll()` is running, any healthy transfer longer than 2 s will lose the lift **while it is still moving**, and the next stacker will be granted it. The arbiter can't stop the first stacker's motion. Either ship this together with the motion team's heartbeats, or construct the arbiter with a lease longer than the slowest transfer until then.

**Changes**
- **Order:** waiting stackers are queued by when their `claim()` started, and the lift passes directly to the oldest one.
- **Leases and recovery:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Releases:** `release()` returns `bool`, and only the holder can free the lift.
- **Tests:** the new cases are in `tests/test_arbiter_lease.cpp`. I didn't edit `src/stacker.cpp` or any other file owned by another team.

**One case without a committed test:** a grant can expire before the blocked thread has woken up. `claim()` then keeps waiting rather than returning without the lift. My test for this passed 200 runs in the plain build but could hang in the sanitizer builds. The hang came from how the test froze the thread, so I removed it.

**Decisions the ticket doesn't settle**
- **Late heartbeat:** if the lease has run out but `poll()` hasn't run yet, `heartbeat()` still succeeds and renews it.
- **Repeat claim by the holder:** it doesn't restart the lease. A reset controller that claims again keeps only the time left on the old grant.
- **Expiry before `claim()` returns:** that stacker goes behind the next waiter. If nobody else is waiting, it gets the lift again straight away, and the expiry fault is still raised.
- **Two blocked calls with the same ID:** they share one grant and count once in `waiting()`.
- **Stale releases:** `LIFT_STALE_RELEASE` is raised on every such call until that stacker claims again. A release from a stacker that never lost a lease just returns `false`, with no fault.

**Remaining limit:** the arbiter identifies callers only by stacker ID. If a stacker loses its lease, claims again and then an old `release()` from the earlier transfer arrives, it will release the new grant. Preventing that needs a per-grant token, which would change the calls the motion team uses.