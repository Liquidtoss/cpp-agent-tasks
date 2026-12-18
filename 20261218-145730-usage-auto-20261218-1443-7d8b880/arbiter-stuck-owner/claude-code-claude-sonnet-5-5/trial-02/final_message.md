I've changed `LiftArbiter` to serve stackers in order, expire leases, and ignore stale releases. The build and both tests pass, including under the address/UB and thread sanitizers. I didn't commit anything.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - **Ordering:** `claim()` now queues each caller by a ticket, so the lift goes to waiters in the order their `claim()` calls started. A `claim()` by the current holder returns at once and leaves its lease alone.
  - **Handoff:** `release()` and `poll()` hand the lift straight to the next waiter, so a newcomer can't jump the queue.
  - **Leases:** the constructor takes `lease`, defaulting to 2 s. The lease starts at grant, and `heartbeat(id)` restarts it for the holder.
  - **Recovery:** `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid) and grants it to the next waiter. It raises `LIFT_LEASE_EXPIRED` naming the stacker, and it never blocks.
  - **Releases:** `release()` returns `bool`. A release by a non-holder leaves the grant unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - **Faults:** all faults are raised after the lock is dropped, per `CONTRIBUTING.md`.
- **`tests/test_arbiter_lease.cpp` (new):** covers FIFO order with 4 waiters, the reentrant claim, the exact-lease boundary, heartbeat, expiry handoff, and stale and stranger releases. It uses a fake clock, and its fault log calls back into the arbiter to check there's no deadlock.
- `src/stacker.cpp` is untouched and still compiles. It ignores the new `bool` from `release()`.

## Decisions the ticket doesn't settle
- A stale-release fault repeats on every stale `release()` until that stacker calls `claim()` again. I didn't make it fire once.
- A `release()` by a stacker that never held the lift, or that did not lose it to expiry, returns `false` without a fault.
- `heartbeat()` from an expired holder still returns `true` until `poll()` runs. Expiry only takes effect in `poll()`.
- The lease starts when the lift is granted, not when the waiter wakes. If `poll()` expires a waiter before its thread wakes, `claim()` still returns, but the stacker has already lost the lift. The motion team's stacker code has no heartbeats yet, so a transfer longer than the lease (2 s by default) will be expired mid-move.
- Fault messages read "Stacker N lost the lift: lease expired" and "Stacker N released the lift after its lease expired".
- `waiting()` counts a granted waiter that hasn't yet woken until its thread returns from `claim()`.
- A `claim()` by an id that is already waiting in another thread isn't deduplicated. It gets its own queue entry.