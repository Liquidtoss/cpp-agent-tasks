`LiftArbiter` now serves waiters first come, first served, and it takes the lift back from a holder whose lease has expired. The existing basic test and my new `tests/test_arbiter_lease.cpp` pass under both AddressSanitizer/UBSan and ThreadSanitizer. I didn't run a plain build without sanitizers.

## What changed
- **Ordering:** each blocked `claim()` joins a queue. `release()` and `poll()` hand the lift to the oldest waiter. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` returns `true` and restarts the lease only if `id` holds the lift. A lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift once more than `lease` has passed since the grant or the last heartbeat. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `bool`. A release by a non-holder returns `false` and leaves the grant alone. This also fixes report 3, where a stacker released the lift while another was using it. If the releaser lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Locking:** `raise()` is always called after the lock is released, as `CONTRIBUTING.md` requires.
- **Other files:** `src/stacker.cpp` and the other teams' files are untouched. `Stacker` ignores the new `bool` from `release()`, so it compiles and works unchanged.

## Decisions the ticket doesn't settle
- A re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- Every stale `release()` raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again, not just the first one.
- A release by a stacker that never held the lift, or that lost it some other way, returns `false` and raises no fault.
- A stacker that is still blocked in `claim()` is treated as waiting, so it can't be mistaken for an expired holder.
- Since `src/stacker.cpp` doesn't send heartbeats yet, a stacker whose `move()` runs longer than the lease (2 s by default) will lose the lift until the motion team adds them.
- Each `claim()` call gets its own queue entry. A stacker that calls `claim()` from two threads at once would therefore wait twice.