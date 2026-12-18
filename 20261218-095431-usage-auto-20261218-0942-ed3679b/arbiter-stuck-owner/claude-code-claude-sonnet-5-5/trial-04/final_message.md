`LiftArbiter` now grants the lift first come, first served. It also has leases, expiry recovery through `poll()`, and a checked `release()`. Both test executables pass in a normal build and under ThreadSanitizer. I did not run the AddressSanitizer build.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`)
- **Ordering:** waiters sit in a FIFO queue. `release()` and expiry hand the lift straight to the front waiter, so a newly arriving `claim()` can't jump ahead. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. A lease starts at the grant. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. `poll()` never waits for the lift. Faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes the third report, where a stale release freed someone else's grant.
- **Tests:** the new test uses a manual clock and covers FIFO order, the exact-lease boundary, heartbeat, handoff on expiry, both fault codes, and stale-release behaviour.
- **Compatibility:** `stacker.cpp`, `stacker.hpp` and the shared basic test are untouched and still work. `release()` now returns `bool` and the constructor has a new defaulted argument, so existing callers compile unchanged.

**Decisions the ticket doesn't settle**
- **Lease on re-claim:** a holder's re-`claim()` doesn't restart its lease. Only `heartbeat()` does.
- **Stale flag lifetime:** the "lost the lift" flag stays until that stacker calls `claim()`. Repeated stale releases each raise `LIFT_STALE_RELEASE`. A release by a stacker that never held the lift returns `false` with no fault.
- **Lease at handoff:** a waiter's lease starts when it is granted, not when it started waiting.
- **Stacker without heartbeats:** `stacker.cpp` doesn't send heartbeats yet. Any `move()` that runs longer than the lease (2 s by default) will lose the lift, and its later `release()` will raise a stale-release fault. The lease may need raising until the motion team adds heartbeats.
- **Expired holder still running:** an expired stacker isn't told it lost the lift. It can still be moving while the next stacker is granted. Only the `LIFT_LEASE_EXPIRED` fault flags that.
- **Duplicate waiters:** two concurrent `claim()` calls with the same id are treated as two separate waiters.

I left the untracked `build/` directory in place.