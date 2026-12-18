I've changed `LiftArbiter` to fix all three field reports. It builds with no warnings, and both the existing test and the new one pass in the normal build and under AddressSanitizer/UBSan and ThreadSanitizer. I didn't touch any file owned by another team, and I haven't committed anything.

**Before rollout:** `Stacker::transfer_tray()` doesn't send heartbeats yet. Under the default 2 s lease, any tray move that holds the lift longer than 2 s plus up to one 100 ms control-loop cycle will now lose the lift. That raises `LIFT_LEASE_EXPIRED`, and the stacker's later `release()` raises `LIFT_STALE_RELEASE`. Either the motion team adds heartbeats first, or the line passes a lease longer than the slowest move until they do.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **Fair order (report 1):** blocked stackers wait in a queue in the order their `claim()` started. When the lift is released or its lease expires, it goes straight to the stacker at the front, so a stacker that releases and immediately claims again can't jump the queue. If the lift is free and nobody is queued, `claim()` grants it at once. A `claim()` by the current holder returns immediately.
  - **Leases:** the constructor takes a lease length (default 2 s). `heartbeat(id)` restarts the holder's lease. A lease starts whenever the lift is granted, including on handoff to a waiting stacker.
  - **Recovery (report 2):** `poll()` takes the lift away only when more than `lease` has passed; exactly `lease` is still valid. It hands the lift to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with a message like "stacker 7 did not renew its lift lease". It never waits for the lift, and faults are always raised after the lock is released, as `CONTRIBUTING.md` requires.
  - **Stale releases (report 3):** `release()` now returns `bool` and does nothing unless the caller holds the lift. `waiting()` counts the stackers queued in `claim()`.
- **`tests/test_arbiter_lease.cpp`** (new): covers first-come-first-served order with four waiters, a releaser re-claiming without jumping the queue, a holder's repeat `claim()`, heartbeats, the exact-`lease` boundary, handing the lift to the next waiter on expiry, both fault codes and their messages, wrong releases, and `poll()` not blocking. Its fault log calls back into the arbiter while a fault is raised, to check that no lock is held at that point.

## Decisions the ticket doesn't settle
1. **A holder's repeat `claim()` doesn't restart the lease.** Only `heartbeat()` does, so a faulty stacker that keeps calling `claim()` still loses the lift.
2. **The lease is measured from the grant itself.** That includes a handoff from `release()` or `poll()`, not just the moment the new holder's thread wakes up.
3. **Stale-release tracking:** a stacker counts as "lost the lift through expiry" until its next `claim()` begins. Each `release()` in that period raises `LIFT_STALE_RELEASE`, not just the first. A wrong `release()` by a stacker whose lease never expired returns `false` with no fault.
4. **A negative lease throws `std::invalid_argument`.** A zero lease is accepted and expires on the first `poll()` after time moves forward.
5. **Two threads using the same stacker ID** aren't treated specially: both just join the queue.
6. **`LiftArbiter` can no longer be copied.** It already held a mutex, so copying never compiled; the header now says so explicitly.