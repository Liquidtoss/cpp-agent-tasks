`LiftArbiter` now serves stackers first come, first served, expires leases from `poll()`, and rejects stale releases. The build is clean and both test executables pass, the existing basic test and my new one. The new one also passes under ThreadSanitizer. I haven't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`**:
  - **FIFO:** `claim()` joins a queue, and `release()` or `poll()` hands the lift straight to the front waiter, so nobody can jump the queue. A `claim()` by the current holder returns immediately and doesn't restart its lease.
  - **Leases:** the constructor takes `lease` (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it for the holder.
  - **`poll()`:** it never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter, and raises `LIFT_LEASE_EXPIRED` naming the stacker. Exactly `lease` is still valid.
  - **`release()`:** it returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - **Faults:** `raise()` is always called after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new) covers:
  - FIFO order with four waiters.
  - Re-claim by the holder.
  - The lease boundary and heartbeat.
  - Expiry handing the lift to a waiter, and expiry with nobody waiting.
  - Stale release and the `claim()` that clears it.
- `src/stacker.cpp` is untouched. It compiles unchanged and ignores the new `bool` return from `release()`. The motion team still needs to add heartbeats, so their stackers will lose the lift if a transfer takes longer than 2 s.

## Decisions the ticket doesn't settle
- A repeat `claim()` by the holder doesn't count as a heartbeat. The ticket says it "keeps its grant", and `heartbeat()` is the only way to extend a lease.
- Handing the lift to a waiter starts that waiter's lease at the moment of the handoff, not when it wakes up.
- `LIFT_STALE_RELEASE` is raised on every stale `release()` until the stacker calls `claim()` again, not just the first one. It is not raised for a `release()` from a stacker that never held the lift.
- A stacker whose lease expired and who calls `claim()` again goes to the back of the queue.
- `poll()` expires at most one holder per call, and only one fault is raised per expiry.
- The lease is measured against the injected `Clock`, as `CONTRIBUTING.md` requires. A `Clock` that isn't monotonic would break expiry.
- The tracking of which stackers lost the lift is only cleared when that stacker calls `claim()`. The set is bounded by the number of stacker ids.
- I didn't handle one stacker id calling `claim()` from two threads at once.