`LiftArbiter` now serves stackers in claim order, uses leases, and recovers from a stacker that faults while holding the lift. It builds without warnings. Both tests pass under AddressSanitizer+UBSan and under ThreadSanitizer. I did not run a build without a sanitizer. I didn't commit anything.

## What changed
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Order:** `claim()` queues each waiter and wakes it only when the lift is handed to it, so the lift goes to waiters in the order their `claim()` calls started. This fixes the starvation. `waiting()` is the queue length, and `holder()` is unchanged.
  - **Leases:** the constructor takes `lease` (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it. It returns `true` only for the holder.
  - **Recovery:** `poll()` takes the lift away when more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter. It never blocks.
  - **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is untouched, which fixes the case where a stacker released the lift while another was using it. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - **Faults:** all faults are raised after the lock is released, as `CONTRIBUTING.md` requires. Time comes only from the injected `Clock`.
- **`tests/test_arbiter_lease.cpp`** (new) uses a manual clock. It covers claim order, a repeat `claim()` by the holder, the exact-`lease` boundary, heartbeats, expiry handoff, the fault message, stale and unknown releases, and re-claiming after expiry.
- **Motion team files:** `src/stacker.cpp`, `stacker.hpp` and `test_arbiter_basic.cpp` are untouched. They compile and pass as they are. Since `Stacker` doesn't send heartbeats yet, a transfer that takes longer than the lease will expire.

## Decisions the ticket doesn't settle
- A repeat `claim()` by the holder returns immediately and does not restart its lease.
- A stale `release()` raises `LIFT_STALE_RELEASE` every time until the stacker calls `claim()` again, not just once.
- A stacker that never held the lift, or that released it normally, gets `false` from `release()` with no fault.
- If the lease expires and nobody is waiting, the lift becomes free.
- If a stacker's `claim()` is called again while the same stacker is already queued, it gets a second queue entry. I didn't guard against this.