`LiftArbiter` now grants the lift first come, first served, expires leases and rejects stale releases. It builds cleanly, and both tests pass in a normal build and under ThreadSanitizer. I didn't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Ordering:** Blocked `claim()` calls queue by ticket, and a release or lease expiry hands the lift straight to the front waiter. That fixes the starvation, because a newcomer can't jump the queue. A `claim()` by the current holder returns immediately and leaves its grant and lease alone.
  - **Leases:** The constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` for the holder, `false` for anyone else. The lease starts when the lift is granted.
  - **Recovery:** `poll()` takes the lift away once more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker and grants the lift to the next waiter. It never blocks.
  - **Stale releases:** `release()` returns `bool`. A non-holder's release changes nothing. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes report 3.
  - **Locking:** Faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new):
  - FIFO order with four waiters.
  - Re-claim by the holder.
  - The exact-lease boundary.
  - Heartbeat.
  - Expiry with handoff to the next waiter, and expiry with nobody waiting.
  - Fault codes and messages.
  - Stale and stranger releases.
  - No stale fault after a re-claim.
- I didn't touch `src/stacker.cpp` or the other files owned by other teams. `Stacker` ignores `release()`'s new return value, so it compiles and works unchanged.

## Decisions the ticket doesn't settle
- **Stale-release tracking:** A stacker stays flagged until it calls `claim()`. Every release it makes in the meantime raises `LIFT_STALE_RELEASE`, not just the first. The set of flagged stackers is never pruned except by `claim()`.
- **Handoff lease:** The next holder's lease starts when `poll()` or `release()` hands it the lift, not when it called `claim()`.
- **Motion team's `Stacker`:** `Stacker` doesn't send heartbeats yet. Any `move()` that runs longer than the lease (2 s by default) will lose the lift at the next `poll()`. The motion team needs to add heartbeats, or `poll()` shouldn't be wired into the control loop until they do.
- **Duplicate claims:** If two threads claim with the same id while another stacker holds the lift, each gets its own queue entry. The ticket only tracks position, so both are served in turn.
- **Re-claim after expiry:** An expired stacker that calls `claim()` again is treated as a new request and queues at the back.