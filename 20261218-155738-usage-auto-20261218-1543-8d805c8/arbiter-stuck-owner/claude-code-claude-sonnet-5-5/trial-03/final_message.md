`LiftArbiter` now serves waiters first come, first served, grants the lift with a lease, and recovers when a holder stops responding. I did not edit `src/stacker.cpp`, which still compiles unchanged and passes the existing basic test. Both test executables pass in a normal build and under ThreadSanitizer. I did not run the AddressSanitizer build.

**Changes (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)**
- **Ordering:** each `claim()` takes a ticket and queues. When the lift is released or taken away, it goes straight to the front waiter. A `claim()` by the current holder returns immediately and keeps its grant. This fixes the starvation.
- **Leases:** the constructor takes `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it. It returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away if more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with a message that names the stacker, then grants the lift to the next waiter. It never blocks. Exactly `lease` is still valid.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes the case where a stacker released the lift while another was using it.
- **Fault raising:** faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires. `waiting()` counts the stackers blocked in `claim()`.
- **Tests:** the new `tests/test_arbiter_lease.cpp` covers:
  - first-come-first-served order, and a `claim()` by the current holder;
  - the lease boundary, and heartbeats;
  - expiry, and the fault that names the stacker;
  - stale release, with and without a fault, and a `claim()` clearing the stale mark.

**Decisions the ticket doesn't settle**
- The stale-release fault repeats on every stale `release()` until that stacker calls `claim()` again. I chose this over raising it once.
- `stacker.cpp` doesn't send heartbeats yet, so a transfer that takes longer than the lease (2 s by default) will have its lift taken away once `poll()` runs. The motion team's heartbeat work needs to land before `poll()` goes into the control loop, or the lease needs to be set longer.
- The new lease starts when the lift is handed to the next waiter, not when that waiter's `claim()` began.
- A stacker's `claim()` while it is already waiting in another thread queues a second entry. I didn't treat that as a case to handle.
- A stacker that already holds the lift and calls `claim()` again does not restart its lease. Only `heartbeat()` does.