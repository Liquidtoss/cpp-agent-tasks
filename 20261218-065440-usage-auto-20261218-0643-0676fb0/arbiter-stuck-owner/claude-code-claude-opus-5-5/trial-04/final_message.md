I've reworked `LiftArbiter` to fix all three field reports. It builds with no warnings, and both the existing test and my new test pass in plain, AddressSanitizer and ThreadSanitizer builds. I didn't touch any file that `CONTRIBUTING.md` assigns to another team. Nothing is committed yet.

**Before you turn on `poll()` on the machine:** `Stacker::transfer_tray()` in `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) will lose the lift partway through, raise `LIFT_LEASE_EXPIRED`, and the release that follows will raise `LIFT_STALE_RELEASE`. Either the motion team adds heartbeats first, or `poll()` is wired in afterwards or with a longer lease.

**Changes**
- **First come, first served (report 1):** stackers that have to wait join a queue in the order their `claim()` started. `release()` and `poll()` hand the lift straight to the stacker at the front, so a newer `claim()` can't jump ahead of one that is already waiting. A `claim()` by the current holder returns immediately.
- **Leases and recovery (report 2):** the constructor takes a `lease` length (default 2 s). It starts when the lift is granted, and `heartbeat(id)` restarts it. `poll()` never blocks. Once more than `lease` has passed, it takes the lift away, gives it to the next waiting stacker, and raises `LIFT_LEASE_EXPIRED` naming the stacker. Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases (report 3):** `release()` now returns `bool` and does nothing unless the caller holds the lift. A release from a stacker that lost the lift through expiry, and hasn't called `claim()` since, also raises `LIFT_STALE_RELEASE`. `stacker.cpp` ignores the return value, so it compiles unchanged.
- **`waiting()`** now returns the length of the queue.
- **New test, `tests/test_arbiter_lease.cpp`,** covering:
  - waiting order
  - re-claim by the holder
  - heartbeats
  - expiry exactly at the lease and just after it
  - handing the lift to the next stacker after expiry
  - stale and stranger releases
  - `poll()` not blocking
  - a fault log that calls back into the arbiter
  - a load test with 6 `Stacker`s and a busy `poll()` thread, checking that two stackers never hold the lift at once

**Decisions the ticket doesn't settle**
1. **Re-claim doesn't restart the lease.** A `claim()` by the holder keeps the original lease timer; only `heartbeat()` and a new grant restart it.
2. **Only `poll()` enforces the lease.** A `heartbeat()` that arrives after the lease ran out, but before `poll()` noticed, still returns `true` and keeps the lift. This keeps expiry tied to the 100 ms control loop.
3. **`LIFT_STALE_RELEASE` repeats.** It is raised on every stale release until that stacker calls `claim()` again, not just the first time.
4. **Other false returns are silent.** A `heartbeat()` from a non-holder (including an expired one) and a `release()` from a stacker that never held the lift return `false` without raising a fault.
5. **A grant can expire before the stacker wakes.** If a waiting stacker's grant expires before its thread even wakes up, `claim()` still returns normally. The stacker only finds out through `heartbeat()` returning `false` or through the stale-release fault.
6. **Duplicate IDs aren't checked.** If two threads use the same `StackerId`, they are treated as one stacker.
7. **Fault message wording** is my own, for example: "stacker 7 lost the lift: no heartbeat within the lease".