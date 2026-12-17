`LiftArbiter` now serves waiting stackers first come, first served. It also has leases, a recovery `poll()` and a checked `release()`. The build passes, both tests pass, and the tests also pass under ThreadSanitizer.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, and a new `tests/test_arbiter_lease.cpp`)
- **Ordering:** each blocked `claim()` joins a queue and waits for its own ticket. A `claim()` by the current holder returns immediately and keeps its grant. `waiting()` is the queue length.
- **Leases:** the constructor takes `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift. It returns `false` otherwise.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away and raises `LIFT_LEASE_EXPIRED` with the stacker's id in the message. It then grants the lift to the next waiter. A lease of exactly `lease` is still valid.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant stays as it was. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, `release()` also raises `LIFT_STALE_RELEASE`. This fixes report 3.
- **Fault locking:** all faults are raised after unlocking, as `CONTRIBUTING.md` requires.
- **Other teams' files:** `src/stacker.cpp` is unchanged and still compiles. It ignores the new `bool` return of `release()`.
- **Tests:** the new tests cover first-come-first-served order, re-claiming, the exact lease boundary, heartbeats, expiry with and without waiters, the stale-release fault and no fault after a re-claim. They use a manual clock.

**Decisions the ticket doesn't settle**
- **Late expiry:** a lease only expires when `poll()` runs. If the lease has run out but `poll()` hasn't run yet, the holder's `heartbeat()` still succeeds and its `release()` still counts as valid.
- **Repeated stale releases:** every stale `release()` raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. The first one doesn't clear the flag.
- **Release by an unrelated stacker:** a stacker that never held the lift, or lost it some other way, gets `false` with no fault.
- **Waiters and `holder()`:** a waiter leaves `waiting()` as soon as it is granted the lift, even if its thread hasn't woken yet. `holder()` already reports it.
- **Stackers that don't heartbeat:** `src/stacker.cpp` doesn't call `heartbeat()` yet. Any transfer that runs longer than the lease, 2 s by default, will lose the lift once `poll()` is running.

The untracked `build/` directory is left over from my build. It isn't in the commit and you can delete it.