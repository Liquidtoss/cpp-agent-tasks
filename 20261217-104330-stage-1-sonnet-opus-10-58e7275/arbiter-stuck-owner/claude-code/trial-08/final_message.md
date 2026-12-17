`LiftArbiter` now serves claims in order, expires leases, and ignores stale releases. The build is clean and both tests pass in a normal build and a ThreadSanitizer build. I didn't run the AddressSanitizer build.

My first run of the new test hung. The cause was a mistake in the test, not in the arbiter. I fixed it and re-ran.

## Changes

- **First come, first served:** blocked `claim()` calls go into a queue and get the lift in arrival order. A `claim()` by the current holder returns immediately and keeps its grant and lease.
- **Leases:** the constructor takes `lease` with a 2 s default. `heartbeat(id)` returns true and restarts the lease only if `id` holds the lift.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed since the grant or last heartbeat. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker, then grants the lift to the next waiter. It never blocks, and it raises the fault outside the lock.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is raised as well.
- **Tests:** `tests/test_arbiter_lease.cpp` uses a fake clock and covers:
  - first-come order
  - re-claim by the holder
  - the lease boundary
  - heartbeats
  - expiry handing the lift to a waiter
  - stale and unknown releases
- **Unchanged:** `src/stacker.cpp`, `tests/test_arbiter_basic.cpp` and the other teams' files.

## Decisions the ticket doesn't settle

- **Stacker lease risk:** `Stacker::transfer_tray` never sends heartbeats yet. Any move longer than 2 s will lose the lift and cause a stale-release fault until the motion team adds heartbeats.
- **No lease refresh on re-claim:** a re-claim by the holder doesn't restart its lease.
- **One stale fault per expiry:** `LIFT_STALE_RELEASE` is raised once per expiry. A second stale release, or a release by a stacker that never held the lift, returns `false` with no fault.
- **Waiting count:** `waiting()` counts only stackers still queued. A waiter that has just been granted the lift but hasn't woken yet is no longer counted.
- **Lease start on hand-off:** the new holder's lease starts when `release()` or `poll()` hands the lift over, not when its thread wakes.