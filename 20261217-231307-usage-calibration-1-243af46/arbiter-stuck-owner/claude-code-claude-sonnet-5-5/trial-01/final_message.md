`LiftArbiter` now serves stackers first come, first served, enforces a lease, and recovers from a stacker that faults while holding the lift. It builds, and the existing basic test and the new lease test pass. Both also pass under ThreadSanitizer. I did not run the AddressSanitizer build.

## What changed
- **Queue:** `claim()` gives each call a ticket, and tickets are served in order. A `claim()` by the current holder returns immediately and keeps its grant.
- **Lease:** the constructor takes `lease` (default 2 s). `heartbeat(id)` returns `true` and restarts the lease only if `id` holds the lift. The lease starts when the lift is granted.
- **`poll()`:** if more than `lease` has passed since the grant or last heartbeat, it takes the lift away. Exactly `lease` is still valid. It then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and grants the lift to the next waiter. It never blocks. The fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`release()`:** it returns `bool`. A stale release returns `false` and leaves the grant unchanged. If the stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes report 3, where an old stacker released the lift while another stacker held it.
- **Motion team's files:** `src/stacker.cpp` and `stacker.hpp` are untouched and still compile and work. `release()` returning `bool` doesn't break `stacker.cpp`, which ignores the result.
- **New test:** `tests/test_arbiter_lease.cpp` covers FIFO order, re-claim, the lease boundary, heartbeats, expiry handoff, stale releases and the fault codes. I did not touch `tests/test_arbiter_basic.cpp`.

## Decisions the ticket doesn't settle
- **Stackers without heartbeats:** until the motion team adds heartbeats, a stacker that holds the lift longer than 2 s will lose it. That is likely wrong for slow moves, so the lease may need tuning or the heartbeats need to land first.
- **Stale-release marker:** it stays set until that stacker calls `claim()`, so repeated stale releases each raise a fault. A stacker that never held the lift, or one that has claimed again, gets `false` with no fault.
- **Re-claim by the holder:** it does not restart the lease. Only `heartbeat()` does that.
- **Duplicate claims:** if the same id is already queued and calls `claim()` again from another thread, it gets a second queue entry.
- **`waiting()`:** it counts only stackers still queued. A stacker that has been granted the lift but hasn't woken yet is no longer counted.
- **Clock use:** the clock is read while the lock is held. It is a cheap call, and nothing else is called under the lock.

`build/` is an untracked build directory left in the repo. There is no `.gitignore`, so delete it if you don't want it.