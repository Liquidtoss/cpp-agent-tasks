I've rewritten `LiftArbiter` to fix the three field reports: waiting stackers are now served in order, the holder keeps the lift through a lease, and stale releases are refused. It builds without warnings, and both the existing test and my new tests pass in the plain, AddressSanitizer and ThreadSanitizer builds. I ran the tests 20 times in a row under the plain and ThreadSanitizer builds with no failures. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one test file; `src/stacker.cpp` and the other team-owned files are unchanged.

## Changes

- **First come, first served (report 1):** `claim()` puts the stacker in a queue and waits until it is granted the lift. `release()` and `poll()` hand the lift straight to the stacker at the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of the others. If the lift is free and nobody is waiting, `claim()` gets it at once. If the caller already holds the lift, `claim()` returns immediately.
- **Leases and recovery (report 2):** the constructor takes `lease` (default 2 s). A lease starts when the lift is granted. `heartbeat(id)` restarts it if `id` holds the lift and returns `false` otherwise. `poll()` never waits for the lift. If more than `lease` has passed, it takes the lift away, hands it to the next waiting stacker, and then raises `LIFT_LEASE_EXPIRED` with the stacker named, e.g. "stacker 1 lost the lift: no heartbeat within the lease". Exactly `lease` is still valid.
- **Stale releases (report 3):** `release()` returns `bool`. A stacker that doesn't hold the lift gets `false` and the grant is untouched. If it lost the lift through lease expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is also raised.
- **Fault rule:** both faults are raised only after the lock is released. The tests use a fault log that calls `holder()` back during `raise()`, which would hang if the lock were still held.
- **Tests:** the new `tests/test_arbiter_lease.cpp` uses a manual clock. It covers:
  - order 2, 3, 4, then a re-queued 1
  - a repeat `claim()` by the holder
  - the lease boundary (exactly `lease` vs. 1 ms more)
  - heartbeats
  - expiry handing the lift to a waiting stacker, whose new lease starts at that moment
  - stale release, and no stale fault once that stacker has claimed again
  - 4 unchanged `Stacker`s doing 800 transfers while `poll()` runs, with no overlap and no faults

## Decisions the ticket doesn't settle

1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does, so a holder that only re-claims will still have its lease expire.
2. **`waiting()` stops counting a stacker as soon as it is granted the lift**, even if its thread hasn't returned from `claim()` yet. It shows as `holder()` instead, so no stacker is counted twice.
3. **A stacker can lose the lift before its thread wakes up.** If the lease runs out between the grant and the wake-up, `claim()` still returns; that stacker no longer holds the lift, and its `release()` is treated as stale.
4. **`LIFT_STALE_RELEASE` is raised on every stale `release()`**, not just the first, until that stacker calls `claim()` again.
5. **A `release()` by a stacker that never lost the lift by expiry** (for example a double release) returns `false` without a fault.
6. **Fault wording:** the ticket only says the message must name the stacker. I used "stacker N …".
7. **`LiftArbiter` can no longer be copied**, since waiting stackers depend on the object they queued in. Copying didn't work before either, because of the mutex.

**Needs the motion team:** `Stacker::transfer_tray` doesn't send heartbeats yet. With the default 2 s lease and `poll()` running in the 100 ms loop, any tray move longer than 2 s will lose the lift and raise `LIFT_LEASE_EXPIRED`. The `release()` at the end of that move will also raise `LIFT_STALE_RELEASE`. They should add heartbeats, or you could pick a longer lease, before the control loop starts calling `poll()`.

I haven't committed anything.