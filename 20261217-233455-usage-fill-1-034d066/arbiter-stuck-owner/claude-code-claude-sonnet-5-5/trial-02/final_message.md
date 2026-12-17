`LiftArbiter` now hands out the lift first come, first served. It also has leases, `heartbeat()`, `poll()` and a `bool` `release()`. The build is clean, and the existing test and my new `tests/test_arbiter_lease.cpp` pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

## What changed
- **Constructor:** it takes a `lease` that defaults to 2 s.
- **Ordering:** each blocked `claim()` joins a queue and is woken only when it is granted the lift. A `claim()` by the current holder returns at once and keeps its grant.
- **`heartbeat(id)`:** it restarts the lease and returns `true` if `id` holds the lift, otherwise `false`. A lease starts when the lift is granted.
- **`poll()`:**
  - It never blocks.
  - If more than `lease` has passed, it takes the lift away and grants it to the next waiter. A gap of exactly `lease` is still valid.
  - It then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker.
- **`release(id)`:**
  - It returns `true` and hands the lift to the next waiter if `id` held it. Otherwise it returns `false` and leaves the grant alone.
  - If `id` lost the lift to lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Motion team's code:** `src/stacker.cpp` is untouched and still compiles. It never sends heartbeats, so any move longer than the lease (2 s by default) will be taken away from it until they add heartbeats.

The tests cover FIFO order, re-claim by the holder, exactly-`lease` validity, heartbeat, expiry handover, the fault codes, and stale and unknown releases.

## Decisions the ticket doesn't settle
- A re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- `LIFT_STALE_RELEASE` is raised on every stale release until that stacker calls `claim()` again, not just the first one.
- A `release()` by a stacker that never held the lift, or that lost it some other way, returns `false` with no fault.
- `waiting()` stops counting a stacker once the lift is granted to it, even if its thread hasn't woken yet.
- A stacker that is granted the lift on expiry gets a fresh lease starting at the `poll()` call.
- The ticket doesn't say what happens when a stacker's `claim()` is granted the lift but the lease expires before its thread wakes. The thread still returns from `claim()` believing it holds the lift, but `holder()` no longer says so. I left this alone.