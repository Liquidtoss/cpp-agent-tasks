`LiftArbiter` now serves stackers first come, first served, and it has leases, `poll()` recovery and checked `release()`. The build is clean, and both the existing test and the new one pass in a plain build and under the thread and address/UB sanitizers. I haven't committed anything.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`):
- **Ordering:** `claim()` puts each caller in a queue under a ticket. A free lift is handed straight to the front waiter, so a newcomer can't jump ahead. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes a lease, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed. Exactly `lease` is still valid. It grants the lift to the next waiter and raises `LIFT_LEASE_EXPIRED` naming the stacker. It never blocks, and the fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Release:** `release()` returns `bool`. A non-holder gets `false` and the grant stays as it was. A stacker that lost the lift to expiry and hasn't called `claim()` since also triggers `LIFT_STALE_RELEASE`.
- **Motion team:** `src/stacker.cpp` and the shared test are untouched and still work, because they ignore the new return value.

**Decisions the ticket doesn't settle:**
- **Repeat stale releases:** each one raises `LIFT_STALE_RELEASE` again until that stacker calls `claim()`.
- **Late heartbeat:** if the lease has passed but `poll()` hasn't run yet, `heartbeat()` still succeeds and restarts the lease. Only `poll()` takes the lift away.
- **Stackers without heartbeats:** `src/stacker.cpp` doesn't send heartbeats yet, so a stacker that holds the lift for more than 2 s during a move will lose it once `poll()` runs. The motion team's heartbeats need to land before the control loop starts calling `poll()`. Alternatively, pass a longer lease.
- **`waiting()`:** a stacker that has just been granted the lift counts as the holder, not as waiting, even if its thread hasn't woken yet.
- **Same ID in two `claim()` calls:** I didn't handle two simultaneous `claim()` calls with the same ID.