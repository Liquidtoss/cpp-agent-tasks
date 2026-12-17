`LiftArbiter` now serves waiting stackers first-come-first-served, expires the holder's lease, and rejects releases from stackers that no longer hold the lift. It builds, and the existing basic test and my new tests pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

I changed only `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. `src/stacker.cpp` is untouched and compiles as is. It ignores the new `bool` that `release()` returns, and it never calls `heartbeat()`, so a stacker that moves a tray for longer than the lease will lose the lift until the motion team adds heartbeats.

- **Order:** blocked `claim()` calls queue up and get the lift in the order they started. This fixes the starvation. A `claim()` by the current holder returns immediately.
- **Lease and recovery:** the lease defaults to 2 s and starts when the lift is granted. `heartbeat(id)` restarts it for the holder and returns `false` for anyone else. `poll()` takes the lift away once more than `lease` has passed, raises `LIFT_LEASE_EXPIRED` naming the stacker, and passes the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `true` only for the holder. Otherwise it returns `false` and changes nothing. If the caller lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This should stop the third report, where a stale release freed the lift under another stacker.
- **Locking:** faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **Tests:** they cover first-come order, the exactly-`lease` boundary, heartbeats, expiry handing the lift to a waiter, and both stale-release cases. They use a fake clock.

Decisions the ticket doesn't settle:
- A holder's repeat `claim()` does not renew its lease.
- `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again, not just the first one.
- A release by a stacker that never held the lift returns `false` and raises no fault.
- If the lease expires but `poll()` hasn't run yet, the holder's `release()` still counts as valid.
- `poll()` expires the lease only when it is called. Expiry therefore lands on the next 100 ms tick.
- A queued waiter's lease starts when it is granted the lift, not when it called `claim()`.

I left a `build/` directory in the repo that I didn't add to `.gitignore`.