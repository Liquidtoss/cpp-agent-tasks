`LiftArbiter` now has first-come-first-served claims, leases, `poll()` recovery and checked releases. It builds, and the existing basic test and the new lease test pass. They also pass under ThreadSanitizer; I didn't run the AddressSanitizer build. I did not commit anything.

## Changes
- **Ordering:** `claim()` queues waiters in the order their calls started. When the lift is freed, it passes straight to the front waiter, so `holder()` changes at that moment. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it. It returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift from a holder whose lease has run out (more than `lease`, so exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. Faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **Releases:** `release()` returns `bool`. A release by a non-holder changes nothing and returns `false`. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Counts:** `waiting()` counts the stackers blocked in `claim()`.
- **Compatibility:** I didn't touch `src/stacker.cpp` or any other team's file. It compiles and works unchanged, since the old two-argument constructor still works and it ignores the new return value of `release()`.
- **Tests:** the new `tests/test_arbiter_lease.cpp` covers FIFO order, the exact-`lease` boundary, heartbeats, expiry and hand-off, stale and unrelated releases, and `poll()` with no waiters. It uses a manual clock.

## Decisions the ticket doesn't settle
1. **Existing stackers will lose the lift.** `src/stacker.cpp` doesn't send heartbeats yet, so any `move()` that runs longer than the lease (2 s by default) will have the lift taken away until the motion team adds them.
2. **Repeat claims by the holder:** a `claim()` by the holder doesn't restart its lease. Only `heartbeat()` does.
3. **Repeated stale releases:** a stacker that expired and keeps releasing without calling `claim()` raises `LIFT_STALE_RELEASE` each time. I read "hasn't called `claim()` since" literally.
4. **Duplicate waiters:** two concurrent `claim()` calls with the same id are queued as separate waiters, and each is granted in turn.
5. **Expiry with no waiters:** the lift becomes free, and the expiry is still recorded so a late release raises the stale fault.
6. **Heartbeat before `poll()` runs:** a heartbeat after the lease has run out but before `poll()` has run still returns `true` and keeps the lift. Expiry only happens in `poll()`.
7. **Lease start on hand-off:** the new holder's lease starts when `release()` or `poll()` hands it the lift, not when its thread wakes up.