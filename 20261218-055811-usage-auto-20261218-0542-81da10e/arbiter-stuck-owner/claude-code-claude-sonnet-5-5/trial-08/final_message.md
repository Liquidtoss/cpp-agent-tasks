`LiftArbiter` now serves claims in order, takes the lift back from a holder whose lease has expired, and reports stale releases. It builds with no warnings, and both test executables pass under the address/UB and thread sanitizers. I haven't committed anything.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Queue:** `claim()` takes a ticket and joins a FIFO queue. The grant is made by `release()` or `poll()`, which pick the next waiter, so no waiter can be skipped. A `claim()` by the current holder returns immediately and keeps the grant. `waiting()` is the queue length.
  - **Leases:** the new constructor takes `lease`, defaulting to 2 s. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
  - **Recovery:** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker, then grants the lift to the next waiter. It never blocks.
  - **Releases:** `release()` returns `bool`. For a non-holder it returns `false` and leaves the grant unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - **Locking:** all faults are raised after the mutex is dropped, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new) uses a fake clock and covers:
  - FIFO order with three waiters.
  - Holder re-claim.
  - The lease boundary (exactly `lease` is valid, one tick more expires).
  - Heartbeat extension.
  - Handover to a waiter on expiry.
  - The new holder's lease starting at grant.
  - Stale release, with and without a fault.
  - Expiry with no waiters.
  - The stale marker clearing on re-claim.
- **Unchanged:** `src/stacker.cpp`, `stacker.hpp` and `test_arbiter_basic.cpp` are untouched. `stacker.cpp` still compiles because it ignores `release()`'s new return value.

## Decisions the ticket doesn't settle
- **Re-claim and the lease:** a `claim()` by the current holder does not restart its lease.
- **Repeated stale releases:** the stale marker stays until that stacker calls `claim()` again. Each further `release()` from it raises `LIFT_STALE_RELEASE` again, rather than only once.
- **No fault for other non-holders:** a `release()` by a stacker that never held the lift, or that holds nothing, returns `false` and raises no fault.
- **Stackers without heartbeats:** `stacker.cpp` doesn't send heartbeats yet. Any `move()` that takes longer than 2 s will lose the lift once `poll()` is wired into the control loop, and that stacker's later `release()` will raise `LIFT_STALE_RELEASE`. The motion team should add heartbeats before `poll()` goes live, or the lease should be set longer for now.
- **Nothing calls `poll()` yet:** the 100 ms control loop isn't in this repo, so recovery won't happen until it is added.
- **One claim per stacker:** the queue assumes each stacker has at most one `claim()` in flight. A second concurrent `claim()` from the same id would simply queue behind the first.