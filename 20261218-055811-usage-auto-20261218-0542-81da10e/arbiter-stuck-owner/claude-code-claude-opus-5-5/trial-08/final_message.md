I've changed `LiftArbiter` to do everything the ticket asks. It builds, and both tests pass in the normal, AddressSanitizer and ThreadSanitizer builds, each run 30 times. `src/stacker.cpp` and the other files `CONTRIBUTING.md` lists as owned by other teams are untouched, and the motion team's code compiles unchanged. I haven't committed anything.

**Important before the control loop starts calling `poll()`:** `Stacker::transfer_tray()` doesn't send heartbeats yet. Once `poll()` is running, any transfer longer than 2 s will lose the lift partway through: it raises `LIFT_LEASE_EXPIRED`, and the stacker's later `release()` raises `LIFT_STALE_RELEASE`. Until someone calls `poll()`, nothing ever expires and the line behaves as it does today. So the motion team's heartbeat change should ship before or together with the `poll()` call.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **First come, first served:** blocked `claim()` calls wait in a queue in arrival order. `release()` and `poll()` hand the lift straight to the first stacker in the queue, so there's never a moment when the lift is free and a newcomer can jump ahead. That is what caused report 1. A `claim()` by the current holder returns immediately.
  - **Leases:** the constructor takes the new `lease` argument, and `heartbeat()` restarts the lease. A lease starts whenever the lift is granted, including when it's handed to the next stacker after a release or an expiry.
  - **Recovery:** `poll()` only takes the mutex briefly and never waits for the lift. When a lease has run out, it takes the lift away, hands it on, and raises `LIFT_LEASE_EXPIRED` with a message such as "stacker 7 lost the lift: no heartbeat for 1001 ms (lease 1000 ms); lift granted to stacker 8".
  - **Stale releases:** `release()` returns `bool` and checks that the caller holds the lift (the old LIFT-187 TODO), which addresses report 3. A stacker that lost the lift through expiry and hasn't claimed since gets `false` and a `LIFT_STALE_RELEASE` fault.
  - Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp` (new)** covers:
  - arrival order and no queue-jumping
  - a holder claiming again
  - heartbeats, and a lease exactly `lease` old still being valid
  - expiry handing the lift on, or freeing it when nobody is waiting
  - stale releases, and releases by stackers that never held the lift
  - report 2: a stacker resets while holding the lift and the others recover through `poll()`
  - four stackers competing with no overlap
  - a fault log that reads the arbiter from inside `raise()`, to show it's never called with the lock held

## Decisions the ticket doesn't settle
1. **Claiming again doesn't restart the lease.** It keeps the current grant and its timer, so only `heartbeat()` extends a lease.
2. **The stale-release mark stays until that stacker calls `claim()` again.** Repeated stale releases each raise a fault, and a successful `heartbeat()` doesn't clear the mark either.
3. **Some wrong releases raise no fault.** A release by a stacker that never held the lift, or a second release after a normal one, just returns `false`.
4. **The constructor throws `std::invalid_argument` if `lease` is zero or negative.**
5. **A stacker that has been granted the lift but whose thread hasn't woken yet no longer counts in `waiting()`, and `holder()` already reports it.**
6. **The expiry check uses the current time when `poll()` runs.** With a 100 ms loop, a faulted stacker actually loses the lift somewhere between `lease` and `lease` + 100 ms after its last heartbeat.
7. **`heartbeat()` and `release()` only check the stacker ID.** If two threads ever share one ID, the arbiter can't tell them apart.
8. **`LiftArbiter` can no longer be copied.**

One more thing: the sanitizer runs left `build-address/` and `build-thread/` folders, and there's no `.gitignore` for build output. Delete them if you don't want them.