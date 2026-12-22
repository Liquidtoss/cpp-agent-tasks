`LiftArbiter` now serves waiting stackers first come, first served, expires leases and rejects stale releases. The build is clean and both tests pass in a plain build, with AddressSanitizer and UndefinedBehaviorSanitizer, and with ThreadSanitizer.

## What changed
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Ordering:** a waiting `claim()` takes a ticket and queues. When the lift is released or expires, it goes straight to the first waiter, so `holder()` changes at once and nobody can jump the queue. A `claim()` by the current holder returns immediately.
  - **Constructor:** `LiftArbiter(clock, faults, lease = 2s)`.
  - **`heartbeat(id)`:** returns true and restarts the lease if `id` holds the lift, false otherwise.
  - **`poll()`:** if more than `lease` has passed, it takes the lift away and raises `LIFT_LEASE_EXPIRED` naming the stacker. It then grants the lift to the next waiter, if any. A lease of exactly `lease` is still valid. It never blocks.
  - **`release(id)`:** now returns `bool`. A non-holder gets false and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - **Faults:** both faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new, driven by a fake clock) covers:
  - first-come ordering and re-claim by the holder;
  - the exact-lease boundary and heartbeat restarting the lease;
  - expiry handing the lift to a waiter, and the fault message naming the stacker;
  - a new holder's lease starting at its grant;
  - stale and unknown releases.
- `src/stacker.cpp` and the other teams' files are untouched. The old test still passes, and `Stacker` ignores the new `bool` from `release()`.

## Decisions the ticket doesn't settle
- A re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- `LIFT_STALE_RELEASE` is raised once per expiry. A repeat release by the same stacker returns false without a second fault, and so does a release by a stacker that never held the lift.
- A stacker that lost the lift and is waiting again after calling `claim()` is no longer treated as stale.
- `waiting()` stops counting a stacker as soon as the lift is granted to it, even if its thread hasn't woken yet.
- When the holder's lease expires with nobody waiting, the lift becomes free and the fault is still raised.
- `poll()` expires one holder per call. That is enough, because the next holder's lease starts at its grant.
- I did not add a heartbeat from inside `claim()` or `Stacker`. Until the motion team adds heartbeats, any transfer that takes longer than the lease will be treated as a fault.