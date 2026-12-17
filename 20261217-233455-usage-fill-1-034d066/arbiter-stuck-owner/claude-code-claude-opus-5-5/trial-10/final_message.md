I've changed `LiftArbiter` to fix all three field reports. The code builds with no warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds, each run 5 times. I only touched the arbiter files and one new test file; none of the files `CONTRIBUTING.md` lists for other teams were edited. Nothing is committed.

**Important before rollout:** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move that holds the lift for more than the lease (2 s by default) will have the lift taken away mid-move. That raises `LIFT_LEASE_EXPIRED`, and when the stacker then calls `release()` it gets `false` and a `LIFT_STALE_RELEASE`. Either the motion team adds heartbeats before `poll()` is wired in, or the lease is set longer than the slowest tray move.

## Changes
- **First come, first served** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`): each blocked `claim()` joins a queue. On release or lease expiry, the lift goes straight to the stacker at the front of the queue. A stacker that just released can't immediately grab the lift back ahead of one already waiting, which caused report 1. If the current holder calls `claim()` again, it returns at once and keeps its grant.
- **Leases and recovery:**
  - The constructor takes a lease length, defaulting to 2 s.
  - `heartbeat(id)` restarts the lease if `id` holds the lift.
  - `poll()` takes the lift from a holder whose lease ran out. It raises `LIFT_LEASE_EXPIRED` ("stacker N lost the lift: …") and hands the lift to the next waiting stacker. This fixes report 2.
  - All time comes from the injected `Clock`.
- **Stale releases:** `release()` returns `bool` and does nothing if the caller doesn't hold the lift, which fixes report 3. Stackers that lost the lift through expiry are remembered until they call `claim()` again; a release from one of them raises `LIFT_STALE_RELEASE`.
- **Faults are raised with the lock released**, as `CONTRIBUTING.md` requires. The test's fault log calls back into `holder()` and `waiting()` to prove this doesn't deadlock.
- **Tests** (`tests/test_arbiter_lease.cpp`) use a fake clock and cover:
  - waiters served in the order they called `claim()`, and no jumping the queue
  - a repeat `claim()` by the holder
  - heartbeats
  - expiry at exactly the lease (still valid) and 1 ms past it
  - the lift passing to the next waiter on expiry, with a fresh lease
  - stale releases
  - a stacker that faults while holding the lift, with an unchanged `Stacker` getting through once a simulated control loop polls

## Decisions the ticket didn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** Only a grant or `heartbeat()` does.
2. **A stacker's lease starts when it is handed the lift**, whether by a release or by `poll()`, not when it called `claim()`.
3. **`waiting()` stops counting a stacker as soon as it is granted the lift**, even if its thread hasn't returned from `claim()` yet.
4. **`LIFT_STALE_RELEASE` is raised on every stale release**, not just the first, until that stacker calls `claim()` again.
5. **A release from a stacker that never held the lift, or is only waiting, returns `false` without raising a fault.**
6. **One expiry per `poll()`.** If the next stacker's lease is already over by the next poll, that poll handles it.
7. **Lease length isn't checked.** A zero or negative lease isn't rejected; it just makes every lease expire on the next `poll()` after the clock moves past the grant time.
8. **A stacker that resets while waiting in `claim()` is out of scope.** It stays in the queue; leases only cover the holder.
9. **`LiftArbiter` can no longer be copied.** I made that explicit, since waiting stackers point into its queue.