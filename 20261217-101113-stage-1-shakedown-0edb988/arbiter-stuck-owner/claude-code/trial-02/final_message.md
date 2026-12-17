`LiftArbiter` now has first-come-first-served claims, leases, `poll()` recovery and stale-release handling. The code builds and both tests pass, including under ThreadSanitizer. I did not run the AddressSanitizer build. I haven't committed anything.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Constructor and queue:** the constructor takes the `lease` argument (default 2 s). Claims go into a FIFO queue, and a `claim()` by the current holder returns immediately and keeps its grant.
  - **Heartbeat and poll:** `heartbeat(id)` restarts the lease if `id` holds the lift. `poll()` takes the lift away once more than `lease` has passed since the grant or last heartbeat (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter. It never blocks.
  - **Release:** `release()` returns `bool`. A release by a stacker that isn't the holder leaves the grant unchanged. If that stacker lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
  - **Locking:** `FaultLog::raise()` is only called after the mutex is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp` (new):** uses a fake clock to check FIFO order with three waiters, re-claim by the holder, the lease boundary, heartbeat, handoff on expiry, both fault codes, and stale releases.
- **Unchanged:** `src/stacker.cpp`, `stacker.hpp` and the shared basic test still compile and pass. The existing `release()` call that ignores the result is still valid.

## Decisions the ticket doesn't settle
- A re-claim by the holder does not restart its lease. Only `heartbeat()` does.
- A stacker stays flagged as "lost the lift to expiry" until it calls `claim()` again. Repeated stale releases each raise `LIFT_STALE_RELEASE`.
- A `release()` by a stacker that never held the lift, or that has claimed again since, returns `false` with no fault.
- The lease starts when a waiter is granted the lift, not when it wakes up. If `poll()` expires a granted waiter before its thread wakes, that thread's `claim()` still returns. I didn't handle that case. It would take a 2 s stall, and it needs a `claim()` signature change to fix.
- Until the motion team adds heartbeats, a stacker whose move runs longer than 2 s will lose the lift and raise `LIFT_LEASE_EXPIRED`. The motion team's heartbeat work should land before this ships.