I changed `LiftArbiter` to cover all five items. It builds, and both tests pass in the plain, AddressSanitizer+UBSan and ThreadSanitizer builds.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`; the new tests are in `tests/test_arbiter_lease.cpp`)
- **First come, first served:** `claim()` takes a ticket and waiters are granted in ticket order. A `claim()` by the current holder returns immediately. A waiter can't miss its grant, even if the lift has already been handed on by the time its thread wakes. I hit exactly that bug in my first version and fixed it.
- **Leases:** the new constructor argument `lease` defaults to 2 s. `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. A lease starts at grant time, including when the lift is handed to the next waiter.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away and grants it to the next waiter. It then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, outside the lock.
- **Stale releases:** `release()` now returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- `waiting()` counts the stackers blocked in `claim()`.
- `src/stacker.cpp` and the other teams' files are untouched. `stacker.cpp` still compiles and works as is. It has no heartbeats yet, so a transfer that outlasts the lease will be revoked.

**Decisions the ticket doesn't settle**
- A holder's repeat `claim()` does not restart the lease. Only `heartbeat()` does.
- `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again, not just the first time.
- A stacker that was never granted the lift, or that released normally, gets `false` and no fault from `release()`.
- `waiting()` drops as soon as a waiter is granted the lift, even if its thread hasn't woken yet.
- The lease clock is read under the arbiter's mutex, so a `Clock` must not call back into the arbiter.