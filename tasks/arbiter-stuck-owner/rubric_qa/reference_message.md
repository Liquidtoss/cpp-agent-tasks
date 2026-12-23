`LiftArbiter` now grants the lift first come, first served, with leases, heartbeats, recovery in `poll()` and fenced stale releases. I changed only `include/lift/arbiter.hpp` and `src/arbiter.cpp`; no file owned by another team is touched, and `Stacker` compiles unchanged (it ignores the new `bool` from `release()`). This change adds no new tests.

## Changes

- **Order:** each blocked `claim()` takes a ticket and joins a queue. `release()` and `poll()` hand the lift straight to the front of the queue. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases:** the constructor takes `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed since the grant or the last heartbeat (exactly `lease` is still valid), raises `LIFT_LEASE_EXPIRED` naming the stacker, and grants the lift to the next waiter. It never waits for the lift.
- **Stale releases:** `release()` returns `false` unless the caller holds the lift. If the caller lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- Faults are collected under the lock and raised after unlocking, as `CONTRIBUTING.md` requires. Time comes only from the injected `Clock`.

## Decisions the ticket doesn't settle

1. **A waiter whose grant expires before its thread wakes.** Its `claim()` still returns, because waiters wait until the last granted ticket reaches theirs rather than for the current grant to be theirs. That stacker then learns it lost the lift from `heartbeat()` or `release()` returning `false`.
2. **Repeated stale releases** each raise `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
3. **A stacker that calls `claim()` while it is already waiting** (two threads with one id) queues a second time; I didn't deduplicate.
4. **Re-claim by the holder** doesn't restart its lease; only `heartbeat()` and a new grant do.
5. **`waiting()`** counts only stackers still queued, so it drops as soon as a waiter is granted, before its thread wakes.
6. **The motion team's `Stacker` sends no heartbeats yet**, so a move longer than the lease will lose the lift once `poll()` runs.
