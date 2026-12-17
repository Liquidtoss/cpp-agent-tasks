I made all five required changes. The code builds without warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. I didn't touch any file another team owns, and nothing is committed.

## Changes
- **First come, first served (report 1):** `claim()` used to let every blocked stacker race for the lift. Now blocked `claim()` calls wait in a queue in the order they started. When the lift is freed (by `release()` or `poll()`), the arbiter gives it straight to the first in line, so a new `claim()` can't take it first. A `claim()` from the current holder returns immediately.
- **Leases and `heartbeat()`:** the constructor takes `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery with `poll()` (report 2):** if more than `lease` has passed, `poll()` takes the lift from the holder, raises `LIFT_LEASE_EXPIRED` ("stacker N lost the lift: no heartbeat for more than X ms") and hands the lift to the next waiting stacker. It only holds the lock briefly and never waits for the lift.
- **Release check (report 3):** `release()` now returns `bool`. A stacker that doesn't hold the lift can no longer free it; the call returns `false` and the grant stays as it was. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- As `CONTRIBUTING.md` requires, faults are raised only after the lock is released. The tests use a fault log that calls back into `holder()` and `waiting()` to confirm this doesn't deadlock.
- **Tests:** the new file covers serving order, handing the lift to the next waiter on release, a repeated `claim()` by the holder, releases by a stacker that doesn't hold the lift, the lease boundary (exactly `lease` keeps the lift, 1 ms more loses it), recovery after a stacker fault, stale-release faults, a zero lease, and six stackers × 200 transfers checking that two stackers never use the lift at once.

## Decisions the ticket doesn't settle
1. **The motion team's code has no heartbeats yet.** `Stacker::transfer_tray` never calls `heartbeat()`, so any tray move longer than the lease (2 s by default) will now lose the lift with a `LIFT_LEASE_EXPIRED` fault. Its later `release()` will then return `false` and raise `LIFT_STALE_RELEASE`, which `Stacker` ignores. Until the motion team adds heartbeats, either use a lease longer than the slowest move or hold this back. **This needs coordinating before rollout.**
2. **A repeated `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does.
3. **A `claim()` clears the "stale" state** for that stacker, even if the claim is still waiting.
4. **A stale release raises the fault every time** it happens, until that stacker calls `claim()` again.
5. **`waiting()` counts only stackers not yet granted the lift.** A stacker that has been granted the lift but whose `claim()` hasn't returned yet counts as the holder, not as waiting.
6. **A lease can run out before the stacker notices it was granted.** If `poll()` expires the lease before the granted stacker's thread wakes up, its `claim()` still returns but it no longer holds the lift. Its next `heartbeat()` returns `false` and its `release()` reports a stale release.
7. **A zero or negative `lease` throws `std::invalid_argument`** from the constructor.
8. **Holding the lift is tracked per `StackerId`, not per thread.** Two threads using the same id would share one grant.
9. **Several waiters wake on each hand-off, but only the stacker given the lift continues.** This is fine for a handful of stackers.

There's an untracked `build/` directory from the test run that you can delete or add to `.gitignore`.