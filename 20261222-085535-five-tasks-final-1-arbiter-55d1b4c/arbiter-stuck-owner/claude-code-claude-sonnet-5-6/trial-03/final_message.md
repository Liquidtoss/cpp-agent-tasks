LIFT-214 is implemented. The build and both test executables pass in normal, AddressSanitizer/UBSan and ThreadSanitizer builds, including 100 repeats of the new tests in each.

**Check this before deploying:** `Stacker::transfer_tray` sends no heartbeats yet. Until the motion team adds them, any move longer than 2 s will have the lift taken away by `poll()` **while the move is still running**, and the next stacker will be granted it. Either ship this together with their heartbeat change, or construct the arbiter with a lease longer than the slowest transfer, at the cost of slower fault recovery. When they add heartbeats, a `false` return should stop the motion.

**Changes** (`arbiter.hpp`, `arbiter.cpp`)
- **Ordering:** waiting stackers are queued, and the lift passes straight to the oldest one, so a later `claim()` can't jump ahead.
- **Leases and recovery:** added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Stale releases:** `release()` now checks ownership and returns `bool`, which fixes the third field report.

New tests are in `tests/test_arbiter_lease.cpp`. I didn't edit any files owned by other teams, and `stacker.cpp` compiles unchanged.

**Decisions the ticket doesn't settle**
1. **Grant lost before `claim()` returns:** if the lease expires before the waiting thread wakes, `claim()` doesn't return. It goes back to the front of the queue, or takes the lift if it's free. `LIFT_LEASE_EXPIRED` is still raised.
2. **Re-claim by the holder:** it doesn't restart the lease; only `heartbeat()` does.
3. **Expired but not yet polled:** the holder still has the lift, so `heartbeat()` renews it and `release()` succeeds.
4. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
5. **Same ID blocked twice:** one grant lets both calls return.

**Remaining limitation:** the arbiter identifies callers only by stacker ID. If a reset stacker has claimed again, a late `release()` or `heartbeat()` from its old run is treated as current. Preventing that would need a token for each grant, which means an interface change the motion team would have to adopt.