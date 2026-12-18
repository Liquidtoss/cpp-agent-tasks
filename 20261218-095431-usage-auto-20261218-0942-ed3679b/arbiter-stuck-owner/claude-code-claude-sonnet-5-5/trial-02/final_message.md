I changed `LiftArbiter` to hand out the lift first come, first served, with leases, `heartbeat()`, `poll()` and a checked `release()`. The project builds and both tests pass, including under ThreadSanitizer. I did not run the AddressSanitizer build. The edits are in `include/lift/arbiter.hpp` and `src/arbiter.cpp`, plus a new `tests/test_arbiter_lease.cpp`. I left `src/stacker.cpp` and the other teams' files alone, and the existing `Stacker` still compiles and works unchanged.

**What changed**
- **Fairness:** waiters queue in the order their `claim()` calls started. When the lift is released, or taken away by `poll()`, the next waiter is granted it right away, so `holder()` shows the new holder immediately. A `claim()` by the current holder returns at once and keeps its grant.
- **Constructor:** `LiftArbiter(clock, faults, lease = 2s)`. The old two-argument form still works.
- **Lease:** it starts when the lift is granted. `heartbeat(id)` restarts it and returns whether `id` is the holder.
- **Recovery:** `poll()` takes the lift away only when more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `bool`. It raises `LIFT_STALE_RELEASE` when the stacker lost the lift through expiry and hasn't called `claim()` since. Faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
- **Tests:** they use a manual clock. They cover first-come-first-served order, re-claim by the holder, the lease boundary, heartbeat, expiry with handoff, and stale and unknown releases.

**Decisions the ticket doesn't settle**
- A stacker that lost the lift raises `LIFT_STALE_RELEASE` on every release until it calls `claim()` again. It is not limited to once.
- A re-claim by the holder doesn't restart its lease. Only `heartbeat()` does.
- `heartbeat()` from the holder succeeds even if its lease has run out but `poll()` hasn't run yet, so the holder keeps the lift.
- `waiting()` drops as soon as a waiter is granted the lift, even if its thread hasn't woken yet.
- Because `src/stacker.cpp` doesn't send heartbeats yet, a stacker whose `move()` takes longer than 2 seconds will lose the lift once `poll()` is wired into the control loop. Until the motion team adds heartbeats, that is expected.
- I didn't wire `poll()` into the 100 ms control loop, since that code isn't in this repository.
- Nothing is done for two threads calling `claim()` with the same stacker id at once. Each gets its own place in the queue.