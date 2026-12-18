`LiftArbiter` now serves claims first come, first served, uses leases, recovers from a stacker that faulted while holding the lift, and ignores stale releases. The build and both tests pass, the new one also under ThreadSanitizer. I didn't run the AddressSanitizer build. I did not commit.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - **Constructor and methods:** it has the new `lease` parameter (default 2 s), `heartbeat()` and `poll()`, and `release()` returns `bool`.
  - **Queue:** claims wait in a FIFO and the lift is handed straight to the next waiter. This is what fixes the starvation, and it also stops a late claimer from jumping the queue.
  - **Lost-lift tracking:** the arbiter remembers which stackers lost the lift to expiry and haven't called `claim()` since. This is what lets `release()` raise `LIFT_STALE_RELEASE`.
  - **Faults:** `LIFT_LEASE_EXPIRED` and `LIFT_STALE_RELEASE` are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
  - **Time:** all time comes from the injected `Clock`.
- **`tests/test_arbiter_lease.cpp`** (new) uses a fake clock. It covers these cases:
  - FIFO order and a re-claim by the holder.
  - A lease of exactly `lease` still being valid, and one tick more expiring.
  - Heartbeat restarting the lease, and the lease starting at the grant.
  - Handing the lift to the next waiter on expiry, and the fault message naming the stacker.
  - Stale and unrelated releases, and a re-claim clearing the stale state.
- `src/stacker.cpp` and the other teams' files are untouched.

## Decisions the ticket doesn't settle
- **Stacker motions longer than the lease:** the current `Stacker::transfer_tray` never sends heartbeats. Until the motion team adds them, any motion longer than 2 s loses the lift, and the stacker's `release()` then raises `LIFT_STALE_RELEASE`.
- **Re-claim by the holder:** it returns at once but does not restart the lease. Only `heartbeat()` does.
- **Heartbeat after expiry:** if the lease has run out but `poll()` hasn't run yet, `heartbeat()` still returns `true` and restarts the lease, because the stacker still holds the lift.
- **Repeated stale releases:** the stale state stays until the stacker calls `claim()` again, so each further stale `release()` raises another `LIFT_STALE_RELEASE`.
- **`waiting()`:** it excludes a waiter that has already been granted the lift but hasn't woken up yet.
- **Same stacker waiting twice:** two threads claiming with the same ID would each queue separately. I didn't treat that as a supported case.