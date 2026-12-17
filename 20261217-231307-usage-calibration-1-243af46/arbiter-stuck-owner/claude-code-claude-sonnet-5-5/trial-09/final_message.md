`LiftArbiter` now serves stackers first come, first served, and it takes the lift back from a holder whose lease has expired. Both the existing basic test and the new lease test pass in a normal build and under ThreadSanitizer. I didn't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **First come, first served:** blocked `claim()` calls wait in a queue, and each waiter has its own ticket. When the lift frees up, it goes straight to the front waiter, so nobody can jump the queue. A `claim()` by the current holder returns immediately and leaves its grant and lease untouched.
  - **Leases:** the constructor takes `lease`, defaulting to 2 s, so existing two-argument callers still compile. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns true only for the holder.
  - **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter, and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. Exactly `lease` is still valid.
  - **Stale releases:** `release()` returns `bool` and only acts if the caller holds the lift. If the caller lost the lift to lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes the report where a stacker released the lift while another was using it.
  - **Fault locking:** faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp` (new):** covers FIFO order across four waiters and the re-claim by the holder. It also covers the lease boundary, heartbeat, expiry handing the lift to the next waiter, the fault messages, and stale and unrelated releases.
- `src/stacker.cpp` is unchanged and builds as is. It never sends heartbeats, so a move that takes longer than the lease will be treated as a fault until the motion team adds them.

## Decisions the ticket doesn't settle
- A `claim()` by the current holder does not restart its lease.
- A stacker stays marked as having lost the lift until it calls `claim()` again. Every `release()` it sends before then raises `LIFT_STALE_RELEASE`, not just the first.
- A `release()` by a stacker that never held the lift, or that already released normally, returns false and raises no fault.
- If the lift is free but others are queued, a new `claim()` joins the queue. This can't normally happen, because the lift is handed to the next waiter the moment it frees.
- A stacker that loses the lift while it is waiting in the queue is not affected, since it only loses a grant it already held.