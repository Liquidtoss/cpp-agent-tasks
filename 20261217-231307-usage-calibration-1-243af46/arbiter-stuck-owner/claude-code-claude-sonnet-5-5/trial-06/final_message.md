`LiftArbiter` now serves claims in order, expires leases and rejects stale releases. The build and both tests pass under the AddressSanitizer/UndefinedBehaviorSanitizer and ThreadSanitizer builds. I haven't committed anything.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`)
- **First come, first served:** blocked claimers wait in a queue. When the lift is released or expires, it goes straight to the head of the queue. A new `claim()` can't jump ahead of someone already waiting. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted, including a handoff from the queue.
- **`poll()`:** if more than `lease` has passed, it takes the lift away. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then hands the lift to the next waiter. It never blocks.
- **`release()`:** it returns `bool`. A non-holder gets `false` and the grant is unchanged. `LIFT_STALE_RELEASE` is raised only if that stacker lost the lift to expiry and hasn't called `claim()` since. `holder()` and `waiting()` still work, and `waiting()` counts the blocked claimers.
- **Faults:** both faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **`src/stacker.cpp`:** untouched. It ignores the new `bool` from `release()`, so it still compiles and works.
- **Tests:** the new test covers claim order, a repeat claim by the holder, the exact-`lease` boundary, heartbeats, expiry and handoff, and the stale-release cases.

**Decisions the ticket doesn't settle**
- **Repeat claim and the lease:** a repeat `claim()` by the holder doesn't restart its lease. Only `heartbeat()` does.
- **No heartbeats yet:** `stacker.cpp` doesn't send heartbeats, so with the 2 s default any hold longer than 2 s will expire once `poll()` is wired in. Until the motion team adds heartbeats, a long `move()` will lose the lift.
- **Stale-release fault:** it is raised on every stale `release()` until the stacker calls `claim()` again, not just the first.
- **Silent `false`:** a `release()` by a stacker that never held the lift, or that already released it, returns `false` with no fault.
- **Late heartbeat:** a heartbeat that arrives after the lease has run out but before `poll()` runs still succeeds. Expiry only happens inside `poll()`.
- **Claiming after expiry:** a stacker that lost the lift and claims again simply joins the back of the queue.
- **Repeat expiry:** the record of expiry is cleared when that stacker claims again. It is not cleared by time.
- **Control loop:** `poll()` isn't wired into the 100 ms control loop here. That loop isn't in this repository.