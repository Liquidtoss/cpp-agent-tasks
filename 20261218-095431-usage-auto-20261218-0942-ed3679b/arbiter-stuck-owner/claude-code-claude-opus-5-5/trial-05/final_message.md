I've changed `LiftArbiter` to fix all three field reports. The build is clean, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds, ten runs each.

**Before rollout:** `Stacker` doesn't send heartbeats yet. Once this ships, any tray move that takes longer than the lease (2 s by default) will have the lift taken away in the middle of the move and handed to another stacker. That raises `LIFT_LEASE_EXPIRED`, and the late `release()` raises `LIFT_STALE_RELEASE`. Either the motion team adds heartbeats first, or the machine is built with a lease longer than its longest move.

## Changes
Only `include/lift/arbiter.hpp`, `src/arbiter.cpp` and a new test file changed. No files owned by other teams were touched, and `src/stacker.cpp` builds and works unchanged.

- **First come, first served (report 1):** stackers waiting in `claim()` queue in the order they called it. When the lift is freed it goes straight to the first stacker in line, so no other stacker can grab it in between. If the lift is free and nobody is waiting, `claim()` grants it at once. If the holder calls `claim()` again, it returns immediately.
- **Leases (report 2):** the constructor takes the new `lease` argument, defaulting to 2 s. A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **`poll()`:** takes the lift away only when more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` with a message like "stacker 3 lost the lift: no heartbeat within the lease" and grants the lift to the next waiting stacker. It only takes the arbiter's mutex briefly and never waits for the lift.
- **`release()` (report 3):** now returns `bool`. When the caller doesn't hold the lift, it returns `false` and leaves the grant alone. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the mutex is released, as `CONTRIBUTING.md` requires. The tests check this with a fault log that calls back into `holder()` and `waiting()`.
- **Tests:** `tests/test_arbiter_lease.cpp` uses a fake clock. It covers:
  - order of service with four waiters;
  - a holder calling `claim()` again;
  - `heartbeat()` returning true or false;
  - the exactly-`lease` boundary;
  - expiry handing the lift to a waiter, and expiry with nobody waiting;
  - stale and unrelated releases, and `claim()` clearing the stale flag;
  - a run of the field fault scenario using real `Stacker`s.

## Decisions the ticket doesn't settle
1. **A holder calling `claim()` again doesn't restart its lease.** The ticket says a lease starts at grant, and that call isn't a new grant. Only `heartbeat()` extends a lease.
2. **`LIFT_STALE_RELEASE` repeats.** It's raised on every stale `release()` until that stacker calls `claim()` again, not just the first time.
3. **Calling `claim()` clears the stale flag** as soon as the call starts, even if the stacker then has to wait.
4. **No fault when a stacker that never held the lift calls `release()`.** It just returns `false`, because the ticket only asks for a fault in the expiry case.
5. **A stacker that loses the lift goes to the back of the line** if it calls `claim()` again. It doesn't get its place back.
6. **The fault message names only the stacker.** It doesn't include the time since the last heartbeat or the next holder.
7. **`release()` isn't marked `[[nodiscard]]`,** so `Stacker` can keep ignoring its return value without warnings.
8. **Stackers sharing the same ID aren't handled specially.** If two threads use one ID, whichever is first in line gets the grant.

Nothing is committed; the changes are in the working tree on `master`.