I changed `LiftArbiter` to cover all five required behaviors. The build and both test executables pass, and the tests also pass under ThreadSanitizer. I didn't run the AddressSanitizer build.

**What changed**
- **Files:** the changes are in `include/lift/arbiter.hpp` and `src/arbiter.cpp`. The new tests are in `tests/test_arbiter_lease.cpp`. I didn't edit `src/stacker.cpp` or any other file owned by another team. It still compiles and works unchanged, but it never sends heartbeats, so any transfer longer than the lease will lose the lift.
- **First come, first served:** blocked `claim()` calls wait in a queue and get the lift in arrival order. The lift is handed straight to the next waiter, so a newly arriving claimer can't jump ahead. A `claim()` by the current holder returns immediately and doesn't change its lease.
- **Leases:** the constructor takes the new `lease` argument, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` for the holder, `false` otherwise. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed, so exactly `lease` is still valid. It then grants the lift to the next waiter and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. `poll()` never blocks, and it raises the fault after releasing the lock, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A call from a non-holder leaves the grant unchanged. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift through expiry and hasn't called `claim()` since. That fixes the field report where a restarted stacker released someone else's grant.
- **Tests:** the new tests cover FIFO order, a repeat claim by the holder, the exact-lease boundary, heartbeat, expiry handing the lift to a waiter, stale and stranger releases, and the faults raised.

**Decisions the ticket doesn't settle**
- **Repeat stale releases:** the stale marker lasts until the stacker's next `claim()`. Every stale `release()` before that raises `LIFT_STALE_RELEASE` again, rather than only the first.
- **Heartbeat after expiry:** a heartbeat that arrives after the lease has run out but before `poll()` runs still succeeds and restores the lease. Only `poll()` takes the lift away.
- **Duplicate waiters:** if the same stacker calls `claim()` from two threads while waiting, each call gets its own place in the queue and its own grant.
- **Nothing to take over:** if the lease expires with nobody waiting, the lift becomes free and the expiry is still reported.
- **Lease on a free lift:** `LIFT_LEASE_EXPIRED` is only raised when a stacker is holding the lift.