`LiftArbiter` now serves claims first come, first served, uses leases, recovers from a stacker that never releases, and ignores stale releases. It builds, and both tests pass in a normal build and under ThreadSanitizer. I didn't run the AddressSanitizer build.

## Changes
- **Queue.** Waiting claims are held in arrival order, each with its own ticket, and the lift goes to the front of the queue. `claim()` by the current holder returns immediately and leaves the grant and lease unchanged.
- **Constructor.** `LiftArbiter(clock, faults, lease = 2s)`, as specified.
- **`heartbeat(id)`.** Restarts the lease and returns `true` if `id` holds the lift. Otherwise it returns `false`.
- **`poll()`.** If more than `lease` has passed, it takes the lift away. A holder at exactly `lease` keeps it.
  - It then grants the lift to the next waiter, if any, and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker.
  - It never blocks, and it raises the fault after releasing the lock, as `CONTRIBUTING.md` requires.
- **`release(id)`.** Now returns `bool`. It returns `true` if `id` held the lift and hands the lift to the next waiter.
  - Otherwise it returns `false` and changes nothing. If `id` lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`waiting()`.** Counts the stackers blocked in `claim()`.
- **Tests.** New file `tests/test_arbiter_lease.cpp` uses a fake clock. It covers:
  - the queue order,
  - the immediate re-claim by the holder,
  - the lease boundary,
  - heartbeats,
  - expiry handing the lift to a waiter,
  - the fault message naming the stacker,
  - stale and stranger releases.
- **Unchanged files.** I didn't touch `src/stacker.cpp`, `tests/test_arbiter_basic.cpp` or the other teams' headers.

## Decisions the ticket doesn't settle
- **Stacker lease expiry.** `Stacker::transfer_tray` doesn't send heartbeats yet. Any `move()` that runs longer than `lease` (2 s by default) will lose the lift when `poll()` runs. Its `release()` then returns `false` and raises `LIFT_STALE_RELEASE`. This will happen until the motion team adds heartbeats.
- **Re-claim and lease.** A re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- **Repeated stale releases.** Each stale `release()` raises the fault again, until that stacker calls `claim()`.
- **Release by a stacker that never held the lift.** It returns `false` with no fault.
- **Late heartbeat.** A heartbeat that arrives after the lease has passed but before `poll()` runs is accepted and restarts the lease.
- **Lease on handover.** The new holder's lease starts at the moment of the grant. It doesn't start when the waiter wakes up.
- **Same stacker twice.** Two simultaneous `claim()` calls from the same stacker id on different threads aren't specially handled. Each waits for its own turn.