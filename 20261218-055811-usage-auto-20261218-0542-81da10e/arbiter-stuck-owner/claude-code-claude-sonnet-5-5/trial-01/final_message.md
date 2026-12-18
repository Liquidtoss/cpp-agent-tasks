`LiftArbiter` now serves claims first come, first served, and it has leases, `heartbeat()`, `poll()` and a `release()` that returns `bool`. The build is clean with `-Wall -Wextra`. Both test executables pass in a plain build, in the ThreadSanitizer build, and in the AddressSanitizer/UndefinedBehaviorSanitizer build.

## What changed
- **Files:** the changes are in `include/lift/arbiter.hpp` and `src/arbiter.cpp`. I didn't touch the motion team's `stacker.cpp` or any other file on the `CONTRIBUTING.md` ownership list. The two-argument constructor still compiles through the 2 s default lease, so `stacker.cpp` is unchanged.
- **First come, first served:** each blocked `claim()` joins a queue. On `release()` or lease expiry the lift goes straight to the front of the queue, so `holder()` changes immediately and a waiter can't be overtaken. A `claim()` by the current holder returns at once.
- **Leases and recovery:** the lease starts when the lift is granted. `poll()` takes the lift only if more than `lease` has passed, so exactly `lease` is still valid. It then grants the lift to the next waiter and raises `LIFT_LEASE_EXPIRED`, with a message naming the stacker. `poll()` never blocks, and faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `true` only for the holder. A non-holder gets `false` and the grant is untouched. If that stacker lost the lift to expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is also raised.
- **Tests:** the new `tests/test_arbiter_lease.cpp` uses a fake clock. It covers claim order, holder re-claim, the exact-lease boundary, heartbeat, expiry handoff, stale and stranger releases, and expiry with no waiters.

## Decisions the ticket doesn't settle
- A holder's repeat `claim()` does not restart its lease.
- A `heartbeat()` from the holder succeeds even if its lease has run out but `poll()` hasn't run yet, so a late heartbeat can save the lift.
- A stale `release()` raises `LIFT_STALE_RELEASE` every time until that stacker calls `claim()` again, not just once.
- The fault only fires for a stacker that lost the lift to expiry. A release from a stacker that never held it just returns `false` with no fault.
- A stacker that lost the lift and reclaims it, then gets a late `release()` from its old session, is indistinguishable from a valid release. Stopping that would need grant tokens, which would change the API.
- `waiting()` drops as soon as a waiter is granted the lift, not when its thread wakes.
- Until the motion team adds heartbeats, any `transfer_tray` whose `move()` runs longer than the lease (2 s by default) will lose the lift when `poll()` runs.