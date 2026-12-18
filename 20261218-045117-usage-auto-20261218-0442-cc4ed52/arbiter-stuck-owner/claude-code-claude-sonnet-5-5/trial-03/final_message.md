`LiftArbiter` now grants the lift first come, first served. It also has leases, a `poll()` recovery step and checked releases. The build is clean with `-Wall -Wextra`. All tests pass in the plain, AddressSanitizer+UBSan and ThreadSanitizer builds. `src/stacker.cpp`, `stacker.hpp` and the shared regression test are untouched.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`):
- **Queue:** waiters sit in a FIFO queue, and the lift is handed directly to the front waiter. This fixes the starvation, since the old code let whichever thread woke first take the lift. A `claim()` by the current holder returns immediately and keeps its grant.
- **Lease:** the constructor takes `lease` (default 2 s). A lease starts at grant time. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` revokes the lift when more than `lease` has passed since the grant or last heartbeat. Exactly `lease` is still valid. It then grants the lift to the next waiter and raises `LIFT_LEASE_EXPIRED` naming the stacker. It never blocks, and all faults are raised outside the lock.
- **Release:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes the third report, where a stale release freed the lift under another stacker.
- **Tests:** the new `tests/test_arbiter_lease.cpp` covers FIFO order, re-claim, the lease boundary, heartbeat, expiry and recovery, and stale and unrelated releases.

**Decisions the ticket doesn't settle:**
- **Stacker leases:** `Stacker::transfer_tray` doesn't send heartbeats yet. With the default 2 s lease, any move longer than 2 s while `poll()` runs will lose the lift and later raise `LIFT_STALE_RELEASE`. This stays true until the motion team adds heartbeats, or someone picks a longer lease.
- **Re-claim by the holder:** it does not refresh the lease. Only `heartbeat()` does.
- **Expiry detection:** it happens only in `poll()`. Until `poll()` runs, an overdue holder can still heartbeat or release normally.
- **Repeated stale releases:** the stale flag lasts until that stacker calls `claim()`. Every release before then raises `LIFT_STALE_RELEASE` again, not just the first.
- **`waiting()`:** it counts queued claimers. A waiter that has just been granted the lift but hasn't woken yet is no longer counted, and `holder()` already shows it.
- **Duplicate claims:** two threads claiming with the same ID at once is not handled specially.