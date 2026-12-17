`LiftArbiter` now serves claims first come, first served and uses leases. It also recovers from a stacker that faults while holding the lift. The build is clean and all tests pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp` or any other file owned by another team. It compiles and works unchanged, because it ignores `release()`'s new `bool` return.

## What changed
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Constructor:** it takes the new `lease` argument, defaulting to 2 s.
  - **First come, first served:** blocked claimers wait in a ticket queue. When the lift is released or taken away, the next waiter is granted it immediately, so a new `claim()` can't jump ahead. A `claim()` by the current holder returns at once and leaves its lease unchanged.
  - **Leases:** `heartbeat(id)` returns `true` and restarts the lease only if `id` holds the lift. A lease starts when the lift is granted.
  - **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter, then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. Exactly `lease` is still valid.
  - **Stale releases:** `release()` returns `true` if `id` held the lift and handed it on. Otherwise it returns `false` and leaves the grant alone. If `id` lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. Faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
  - `holder()` and `waiting()` behave as documented. `waiting()` counts only the stackers blocked in `claim()`.
- **`tests/test_arbiter_lease.cpp`** is new and uses a manual clock. It covers:
  - first-come-first-served order, and re-claim by the holder;
  - the exact-lease boundary;
  - heartbeat;
  - expiry handing the lift to a waiter;
  - the new lease starting at the handoff;
  - stale and unknown releases.

## Decisions the ticket doesn't settle
- **Handoff:** the lift goes to the next waiter at release or expiry, not when that waiter's thread wakes. `holder()` shows the new holder straight away, and its lease starts then.
- **Stale-release flag:** it stays set until that stacker calls `claim()`, so repeated stale releases each raise a fault. It isn't cleared after the first fault.
- **Unknown releases:** a `release()` by a stacker that never held the lift, or that was released normally, returns `false` and raises no fault.
- **`heartbeat()` after expiry:** it returns `true` if the lease has expired but `poll()` hasn't run yet, because the stacker still holds the lift. It restarts the lease and saves the grant.
- **Re-claim by the holder:** it doesn't restart the lease. Only `heartbeat()` does.
- **No heartbeats yet:** until the motion team adds heartbeats to `src/stacker.cpp`, any transfer that holds the lift longer than 2 s will be revoked once `poll()` runs. They should add heartbeats, or the deployment should set a longer lease.
- **Build directory:** `build/` is untracked and isn't in `.gitignore`.