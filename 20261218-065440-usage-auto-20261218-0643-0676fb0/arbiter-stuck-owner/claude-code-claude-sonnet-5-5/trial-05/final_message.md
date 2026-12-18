I've reworked `LiftArbiter` to do everything in the ticket. It builds, and the existing basic test and the new lease test pass. I also ran both under ThreadSanitizer with no reports. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp` or any other file owned by another team.

**Changes** (in `include/lift/arbiter.hpp`, `src/arbiter.cpp`, and new `tests/test_arbiter_lease.cpp`):
- **First come, first served:** blocked `claim()` calls now wait in a queue and get the lift in arrival order. Each waiter has its own ticket, so a wake-up never lets the wrong stacker through. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes a `lease` that defaults to 2 s, and `heartbeat(id)` restarts the lease only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` is still valid. It grants the lift to the next waiter, then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. It never blocks, and faults are raised after the lock is released.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. A stacker that lost the lift to expiry and hasn't called `claim()` since also raises `LIFT_STALE_RELEASE`. That is the case behind your third field report: a faulted stacker came back and released the lift someone else now held.
- **Tests:** the new tests cover arrival order, re-claim by the holder, the exact-lease boundary, heartbeat, expiry with and without waiters, and both stale-release cases. They use a fake clock.

**Decisions the ticket doesn't settle:**
- A re-`claim()` by the holder doesn't refresh its lease. Only `heartbeat()` does.
- The "lost the lift to expiry" flag is cleared when the stacker calls `claim()`, not when it is granted the lift. Until then, every release by that stacker raises `LIFT_STALE_RELEASE`.
- A stacker that is waiting in `claim()` isn't treated as having lost the lift to expiry.
- `stacker.cpp` doesn't send heartbeats yet. Any `move()` that runs longer than the lease will be cut off once the control loop calls `poll()`. Until the motion team adds heartbeats, keep the lease longer than their longest move, or don't call `poll()`.
- `poll()` can be called from any thread, and it only does anything when the lease has expired.

`build/` is an untracked build directory I left behind, so you may want to delete it or add it to `.gitignore`.