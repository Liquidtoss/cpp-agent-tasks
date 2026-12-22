LIFT-214 is implemented: `LiftArbiter` now serves stackers in order, takes the lift back from a faulted holder, and rejects stale releases. It builds without warnings. The existing test and a new one pass 15 times in a row in normal, AddressSanitizer/UBSan and ThreadSanitizer builds. Nothing is committed.

## Before you deploy
- **Moves longer than 2 s will lose the lift.** `src/stacker.cpp` doesn't send heartbeats yet. Once `poll()` is running, any `transfer_tray()` that holds the lift for more than 2 s loses its lease, and **the next stacker gets the lift while the first is still moving**. Until the motion team adds heartbeats, pass a lease longer than the slowest move, or hold off on calling `poll()`.
- **Motion must stop when `heartbeat()` returns `false`.** The arbiter can't stop a stacker that has lost the lift.
- **`poll()` still has to be called.** The control loop isn't in this repository. Without `poll()`, a faulted holder still blocks the line.

## What changed
- **`arbiter.hpp` and `arbiter.cpp`:**
  - Waiting claims are queued. `release()` and `poll()` hand the lift directly to the oldest one, so a new claim can't jump in.
  - I added the lease, `heartbeat()`, `poll()` and the `bool` result from `release()`.
  - Faults are raised only after unlocking.
- **`tests/test_arbiter_lease.cpp` (new):** covers ordering, exact lease limits, recovery, stale releases, fault callbacks into the arbiter, and concurrent transfers.
- **`README.md`:** has a short section on leases.

No files owned by other teams were changed.

## Decisions the ticket doesn't settle
1. **Repeat claim by the holder:** it doesn't restart the lease; only a heartbeat does.
2. **Late heartbeat or release:** if the lease has run out but `poll()` hasn't acted yet, the stacker still holds the lift. Both calls succeed and no fault is raised.
3. **Lease expires before a granted stacker's thread wakes:** its `claim()` still returns, although the lift has moved on. It isn't put back in the queue. Calling `heartbeat()` straight after `claim()` detects this.
4. **Same stacker claiming twice while waiting:** each call keeps its own place in the queue and counts separately in `waiting()`. This could happen if a controller resets while waiting. If nobody uses the extra grant, it ends when the lease expires.
5. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker claims again. A release by a stacker that never lost a lease just returns `false`.
6. **Order of events on expiry:** the next stacker gets the lift before `LIFT_LEASE_EXPIRED` is raised, so a fault handler that calls `holder()` normally sees the new holder.
7. **Lease length:** it isn't validated. With zero or a negative value, grants expire almost immediately.