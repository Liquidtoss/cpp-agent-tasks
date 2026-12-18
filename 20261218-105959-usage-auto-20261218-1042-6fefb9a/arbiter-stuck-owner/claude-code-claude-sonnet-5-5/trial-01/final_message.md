I've changed `LiftArbiter` to grant the lift first come, first served and to take it back from a holder whose lease runs out. The build is clean and both tests pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

## What changed
- **Queueing:** `claim()` now takes a ticket and waits for that ticket to be granted. When the lift is released or taken away, `grant_next()` hands it to the next waiter in order. This fixes the starvation report.
- **Reentrant claim:** if the stacker that holds the lift calls `claim()` again, it returns immediately and the grant is unchanged.
- **Leases:** the constructor now takes `lease` (default 2 s). `heartbeat()` restarts the lease for the holder and returns false for anyone else. `poll()` takes the lift away when more than `lease` has passed. A lease of exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker, outside the lock, and grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` now returns `bool`. A non-holder gets `false` and the grant stays as it was. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes the report of a stacker releasing the lift while another was using it.
- **Existing code:** `src/stacker.cpp` is untouched and still compiles, since it ignores the new return value. Nothing owned by another team was edited.
- **Tests:** I added `tests/test_arbiter_lease.cpp`. It covers first-come order, reentrant claim, the exact-lease boundary, heartbeat, expiry handoff, both faults, and the case where a stranger releases without a fault.

## Decisions the ticket doesn't settle
- **Reentrant claim and lease:** a repeated `claim()` by the holder does not restart the lease. Only `heartbeat()` does.
- **Lease start:** the lease starts when the lift is granted, not when the waiting thread wakes up.
- **Heartbeat after expiry:** if the lease has expired but `poll()` hasn't run yet, the holder still holds the lift, so `heartbeat()` returns true and revives it. Expiry only takes effect in `poll()`.
- **Stale-release marker:** a stacker that lost the lift stays marked until it calls `claim()` again. A later stale release raises `LIFT_STALE_RELEASE` each time it happens.
- **Stackers that fault:** because `src/stacker.cpp` doesn't send heartbeats yet, any transfer that runs longer than the lease (2 s by default) will now be revoked mid-move. The motion team needs to add heartbeats, or the lease needs raising until they do.
- **Waiting stackers:** `claim()` has no timeout or cancel, so a waiting stacker that faults stays in the queue. When the lift is granted to it, it holds the lift until its lease expires and `poll()` takes it back.