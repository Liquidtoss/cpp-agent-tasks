I've changed `LiftArbiter` so it serves stackers first come, first served, takes the lift back from a stacker that stops sending heartbeats, and ignores releases from a stacker that no longer holds the lift. It builds, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. The new test also passed 50 repeated runs under ThreadSanitizer. Nothing is committed.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **First come, first served (report 1):** each `claim()` joins a queue. When the lift is freed it goes straight to the first stacker in the queue, so a stacker that just released it can't grab it back ahead of one that was waiting. A `claim()` by the current holder returns immediately and keeps its grant and lease.
  - **Leases:** the constructor takes a `lease` argument, default 2 s. `heartbeat(id)` returns `true` and restarts the lease only if `id` holds the lift, otherwise `false`.
  - **Recovery (report 2):** `poll()` only takes the arbiter's internal lock briefly and never waits for the lift. When more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, gives it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED`. The fault message names the stacker.
  - **Stale releases (report 3):** `release()` returns `bool`. A release by a stacker that doesn't hold the lift returns `false` and leaves the grant alone. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - As `CONTRIBUTING.md` requires, faults are raised only after the lock is released. A test raises faults through a fault log that calls back into `holder()`, and it doesn't deadlock.
- **`tests/test_arbiter_lease.cpp` (new):** covers claim order, no grabbing the lift back, reclaiming while holding, heartbeats, the exact-lease boundary, expiry with and without waiting stackers, the new holder's lease starting at grant time, stale and non-holder releases, and four `Stacker`s running concurrently.
- I didn't touch any file another team owns. `src/stacker.cpp` compiles unchanged and simply ignores `release()`'s new return value. I left `[[nodiscard]]` off `release()` so their code builds without warnings.

## Decisions the ticket doesn't settle
1. **When the lease starts:** at the moment the lift is handed over (on `release()` or `poll()`), not when the waiting stacker's `claim()` call returns. With a 2 s lease and a 100 ms poll the gap doesn't matter.
2. **`waiting()`** counts stackers that are queued and not yet granted the lift. A stacker that has been granted the lift but whose `claim()` hasn't returned yet isn't counted, so `waiting()` is exact right after a `release()`.
3. **Stale-release faults are raised every time.** Repeated stale `release()` calls each raise `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. Calling `claim()` clears the stale status as soon as the call starts, even while it's still waiting.
4. **A non-holder release that isn't stale** (for example, a stacker that never held the lift) returns `false` and raises no fault.
5. **Same stacker ID from two threads:** if a second thread calls `claim()` with an ID that is already waiting (not holding), it queues as a separate entry. The ticket didn't cover this case.
6. **Lease value:** I don't check the `lease` argument, so a lease of 0 or less makes any holder expire on the next `poll()` that sees time has passed.
7. **Leases only matter once something calls `poll()` and stackers send heartbeats.** Until the motion team adds heartbeats, any transfer longer than 2 s will be treated as a fault as soon as the control loop calls `poll()`. Roll this out together with their heartbeat change.