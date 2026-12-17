I've changed `LiftArbiter` to cover all three field reports. It builds with no warnings, and both the existing test and the new one pass in the plain, address-sanitizer and thread-sanitizer builds (each run five times). I edited only `include/lift/arbiter.hpp`, `src/arbiter.cpp` and the new `tests/test_arbiter_lease.cpp`; no file owned by another team was touched. I haven't committed anything.

**Before you deploy:** `Stacker::transfer_tray()` doesn't send heartbeats yet. With the default 2 s lease, any tray move longer than 2 s will lose the lift partway through. The next waiting stacker gets it, `LIFT_LEASE_EXPIRED` is raised, and the original stacker's `release()` then raises `LIFT_STALE_RELEASE`. Either the motion team's heartbeat change ships first, or the line is built with a longer lease until it does.

## Changes

- **First come, first served (report 1):** stackers waiting in `claim()` join a queue and are served in the order their calls started. When the lift is released, it goes straight to the next stacker in line. A stacker that releases and immediately claims again can't jump ahead of those already waiting. A `claim()` by the current holder returns immediately.
- **Leases and recovery (report 2):**
  - The constructor takes a `lease` (default 2 s).
  - `heartbeat(id)` restarts the lease if `id` holds the lift.
  - `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid), raises `LIFT_LEASE_EXPIRED` naming the stacker, and hands the lift to the next waiting stacker. It never waits for the lift.
- **Stale releases (report 3):** `release()` now returns `bool`. If the caller doesn't hold the lift, it returns `false` and nothing changes. If that stacker lost the lift through lease expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`. Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`waiting()`** now returns the number of stackers in the queue.
- **New tests (`tests/test_arbiter_lease.cpp`)** use a manual clock and a fault log that reads the arbiter from inside `raise()`, so raising a fault while holding the lock would deadlock the test. They cover:
  - serving order and no queue-jumping
  - a holder claiming again
  - heartbeats and the exact-lease boundary
  - handing over after expiry, and the new holder's lease starting at handover
  - stale and unrelated releases
  - `poll()` never blocking
  - a stress test with four unchanged `Stacker`s and a busy poller, checking that only one is ever on the lift

## Decisions the ticket doesn't settle

1. **A holder claiming again doesn't restart its lease.** "Keeps its grant" could be read either way; only `heartbeat()` restarts the lease. It does clear the stacker's "lost its lease" flag.
2. **`LIFT_STALE_RELEASE` repeats.** Every `release()` from a stacker that lost its lease raises it again until that stacker calls `claim()`, not just the first one.
3. **A non-holder that isn't flagged as stale gets `false` with no fault**, for example a release from a stacker still waiting in the queue, or an unknown ID.
4. **The lease is timed from `poll()`'s own clock reading.** After an expiry handover, the new holder's lease starts at that `poll()`'s timestamp; after a normal release, it starts when `release()` is called.
5. **`waiting()` drops as soon as the lift is handed over,** a moment before the woken thread actually returns from `claim()`. At that point `holder()` already shows the new holder.
6. **I didn't mark `release()` `[[nodiscard]]`,** because `src/stacker.cpp` ignores its result and would start producing warnings.
7. **The copy constructor is explicitly deleted.** The class already couldn't be copied because it holds a mutex, so no caller is affected.