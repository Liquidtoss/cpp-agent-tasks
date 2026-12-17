`LiftArbiter` now serves stackers first come, first served, expires the lift after a lease, and rejects stale releases. The build is clean and both tests pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Ordering:** blocked `claim()` calls wait in a FIFO queue. A `claim()` by the current holder returns immediately and keeps its grant.
  - **Constructor:** it takes `lease`, which defaults to 2 s.
  - **`heartbeat(id)`:** it restarts the lease and returns `true` for the holder, and returns `false` for anyone else.
  - **`poll()`:** if more than `lease` has passed since the grant or last heartbeat, it takes the lift away and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. It then grants the lift to the next waiter. It never blocks.
  - **`release()`:** it now returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - **Locking:** faults are raised after the lock is released.
  - **Unchanged:** `holder()` and `waiting()` work as before, and `waiting()` counts only stackers blocked in `claim()`.
- **`tests/test_arbiter_lease.cpp`** (new) uses a fake clock and covers:
  - FIFO order
  - a re-claim by the holder
  - the exact-lease boundary
  - heartbeat
  - expiry handover
  - the fault codes and message
  - stale releases
- **`src/stacker.cpp`** is untouched. It ignores the new `bool` from `release()` and still compiles and works.

## Decisions the ticket doesn't settle
- A re-claim by the holder does not restart its lease. Only `heartbeat()` does.
- A stale release keeps raising `LIFT_STALE_RELEASE` on every repeat until the stacker calls `claim()` again. It doesn't raise just once.
- A `release()` by a stacker that never held the lift, or that lost it some other way, returns `false` with no fault.
- Until the motion team adds heartbeats, any hold longer than 2 s is revoked as soon as `poll()` runs. That includes a normal slow `move()`. I left the default at 2 s as the ticket specified.
- The expired stacker's thread may still be running its motion when the next stacker gets the lift. The arbiter can't prevent that.

I left the untracked `build/` directory in place.