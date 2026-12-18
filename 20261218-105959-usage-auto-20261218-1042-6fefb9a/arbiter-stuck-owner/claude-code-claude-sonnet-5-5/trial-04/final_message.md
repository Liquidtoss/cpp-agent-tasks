I changed `LiftArbiter` to meet all five requirements. It builds, and both tests pass: the existing `test_arbiter_basic` and a new `tests/test_arbiter_lease.cpp`. The ThreadSanitizer build also passes. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp` or any other team-owned file. The `build/` directory is untracked and I left it in place.

## What changed
- **First come, first served:** `claim()` now queues blocked stackers by arrival ticket. A claim by the current holder returns at once and leaves its grant and lease untouched. `waiting()` is the number of stackers blocked in `claim()`.
- **Leases:** the constructor takes `lease` (default 2 s). A lease starts at the grant, and `heartbeat(id)` restarts it and returns whether `id` is the holder.
- **Recovery:** `poll()` takes the lift away once the holder has been silent for more than `lease`. Exactly `lease` is still valid. It then raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `bool`. A release by a non-holder returns `false` and leaves the grant alone. It raises `LIFT_STALE_RELEASE` only if that stacker lost the lift to expiry and hasn't called `claim()` since.
- **Locking:** faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.

The new tests cover:
- first-come-first-served ordering
- re-claim by the holder
- the exact-lease boundary
- heartbeat
- expiry with and without waiters
- the stale-release fault
- an unknown stacker's release
- the existing `Stacker` working unchanged

## Decisions the ticket doesn't settle
- **Stackers without heartbeats:** the current `Stacker::transfer_tray` never sends heartbeats. A `move()` longer than the lease will therefore lose the lift once `poll()` runs. Its later `release()` then returns `false` and raises `LIFT_STALE_RELEASE`. This is expected until the motion team adds heartbeats, and they may want a longer lease until then.
- **Lease on re-claim:** a holder's repeat `claim()` doesn't restart its lease.
- **Repeated stale releases:** every stale release raises the fault until that stacker calls `claim()` again.
- **Repeated expiry faults:** each lease expiry raises its own `LIFT_LEASE_EXPIRED`. Expiry is checked only when `poll()` runs.
- **Wake-up race:** a waiter is granted the lift before its thread wakes. If the lease expired in that gap, that stacker would still return from `claim()` believing it holds the lift. That would need a stall longer than the lease.
- **Same stacker claiming twice:** if two threads claim with the same id, each gets its own place in the queue.