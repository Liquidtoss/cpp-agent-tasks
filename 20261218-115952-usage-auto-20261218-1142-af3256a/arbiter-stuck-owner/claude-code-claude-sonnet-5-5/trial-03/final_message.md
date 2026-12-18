I've changed `LiftArbiter` to cover all five points. The project builds and both tests pass, including under ThreadSanitizer. The existing `test_arbiter_basic` is unchanged, and so is `src/stacker.cpp`. I added `tests/test_arbiter_lease.cpp`, which covers first-come-first-served order, the lease boundary, heartbeats, expiry, handoff and stale releases.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **Starvation (report 1):** `claim()` now queues waiters first-in, first-out. When the lift is released or taken away, it goes straight to the next waiter in line, so a later `claim()` can't jump ahead. A `claim()` by the current holder returns immediately and leaves its grant alone.
- **Stuck lift (report 2):** the constructor takes a `lease` (default 2 s), and `heartbeat(id)` restarts it. `poll()` takes the lift away once more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. `poll()` never blocks.
- **Wrong stacker released (report 3):** `release()` returns `bool` and only releases if `id` holds the lift. A stacker that lost the lift to expiry and hasn't called `claim()` since also raises `LIFT_STALE_RELEASE`.
- **Locking:** faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.

**Decisions the ticket doesn't settle**
- A repeat `claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- A stacker that lost the lift by expiry raises `LIFT_STALE_RELEASE` on every `release()` until it calls `claim()` again, not just the first time.
- A `release()` by a stacker that never held the lift, or that releases twice, returns `false` and raises no fault. Only a release after lease expiry raises one.
- If a lease has run out but `poll()` hasn't run yet, `heartbeat()` and `release()` from the holder still succeed.
- A waiter handed the lift is counted out of `waiting()` at the moment of the grant, before its thread wakes.
- A new lease starts when the lift is handed over, not when the waiter's thread wakes.
- **Needs a decision from the motion team:** `src/stacker.cpp` doesn't call `heartbeat()` yet. Any `move()` that takes longer than the lease (2 s by default) while `poll()` is running will lose the lift mid-move, until the motion team adds heartbeats.

`build/` is an untracked build directory from my test run. I left it in place, so delete it or add it to `.gitignore` as you prefer.