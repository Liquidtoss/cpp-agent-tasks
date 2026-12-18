I changed `LiftArbiter` to grant the lift first come, first served, with leases, `poll()` recovery and stale-release detection. The code builds and both the existing test and the new one pass under the AddressSanitizer/UndefinedBehaviorSanitizer and ThreadSanitizer builds. I didn't touch `src/stacker.cpp`, which still compiles unchanged because the new constructor argument is defaulted. The `release()` return value is simply ignored there.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - `claim()` queues waiters and grants the lift in the order the calls started. A `claim()` by the current holder returns at once and keeps its grant.
  - The constructor takes `lease` (default 2 s). A lease starts when the lift is granted.
  - `heartbeat(id)` restarts the lease and returns `true` only for the holder.
  - `poll()` takes the lift away once more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then hands the lift to the next waiter. It never blocks.
  - `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - `waiting()` counts the stackers blocked in `claim()`.
  - Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`:** new test using a manual clock. It covers:
  - first-come-first-served order;
  - re-claim by the holder;
  - `release()` by a non-holder;
  - the lease boundary (exactly `lease` is still valid);
  - heartbeat;
  - expiry and hand-off to a waiter;
  - the fault code and message;
  - the stale-release fault;
  - clearing of the stale state by a later `claim()`.

## Decisions the ticket doesn't settle
- **Stale-release scope.** `LIFT_STALE_RELEASE` is raised only for a stacker that lost the lift to expiry. A release by a stacker that never held the lift returns `false` quietly.
- **Repeat stale releases.** Each stale release raises the fault again until the stacker calls `claim()`.
- **Re-claim by the holder.** It does not restart the lease. Only `heartbeat()` does.
- **Existing stackers.** `src/stacker.cpp` sends no heartbeats yet. Any `move()` that holds the lift longer than the lease will lose it once `poll()` runs. If it then calls `release()`, that raises `LIFT_STALE_RELEASE`. The motion team needs to add heartbeats before `poll()` goes into the control loop.
- **Waiting stackers.** The queue holds one entry per `claim()` call, so waiting stackers are not checked against the lease, and a stacker whose `claim()` is already blocked stays queued. I didn't add deduplication for a stacker that claims twice at the same time.