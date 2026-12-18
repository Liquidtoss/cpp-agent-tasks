I've reworked `LiftArbiter` for all three field reports. It builds with no warnings and both tests pass: the existing `test_arbiter_basic` and my new `test_arbiter_lease`. They also pass under AddressSanitizer and ThreadSanitizer, each run 20 times in a row. I only edited `include/lift/arbiter.hpp` and `src/arbiter.cpp`, plus the new test file; I left the other teams' files alone, as `CONTRIBUTING.md` asks. Nothing is committed.

## Changes
- **Report 1, starvation:** stackers that call `claim()` now join a queue and get the lift in the order they arrived. When a stacker releases, the lift passes straight to the front of the queue, so a stacker that releases and immediately claims again goes to the back. A `claim()` by the current holder returns immediately and keeps its grant.
- **Report 2, hang after a fault:**
  - The constructor takes a `lease` (default 2 s). The lease starts when the lift is granted.
  - New `heartbeat(id)` restarts the lease if `id` holds the lift and returns whether it did.
  - New `poll()` takes the lift away once more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with the stacker's id in the message and grants the lift to the next waiter. It never waits for the lift.
- **Report 3, wrong stacker releasing:** the old `release()` freed the lift no matter who called it, so a stacker whose controller had reset could take it away from the current user. `release()` now returns `bool`. Only the holder can release; any other call returns `false` and changes nothing. If the caller had lost the lift through lease expiry, it also raises `LIFT_STALE_RELEASE`.
- `src/stacker.cpp` compiles unchanged and simply ignores the new `release()` return value. Faults are always raised after the lock is released, and the tests check this with a fault log that calls back into the arbiter.
- **Tests** (`tests/test_arbiter_lease.cpp`) cover:
  - serving order, including a stacker trying to cut in after releasing
  - the holder claiming again
  - wrong-stacker `release()` and `heartbeat()` calls
  - the lease boundary: exactly `lease` is still valid, 1 ms more expires it
  - expiry passing the lift to the next waiter
  - stale releases
  - a reproduction of report 2, where the holder never releases and a 100 ms poll loop frees the line
  - a 4-thread stress test checking that two stackers never use the lift at once

## Decisions the ticket doesn't settle
1. **`waiting()` drops as soon as the lift is handed over**, even if that stacker's thread hasn't woken yet. A granted stacker is no longer waiting for the lift.
2. **Re-claiming doesn't restart the lease.** "Keeps its grant" is read as keeping the original lease time too; only `heartbeat()` extends it.
3. **The lease starts when the lift is handed over, not when the stacker's thread wakes.** If the lease expires during that gap, the stacker's `claim()` still returns, but `heartbeat()` returns `false`.
4. **A stale release raises the fault every time**, until that stacker calls `claim()` again. A wrong-stacker release by one that never lost the lift through expiry, such as a double release, just returns `false` with no fault.
5. **The `LIFT_LEASE_EXPIRED` fault is raised once per expiry.** Later `poll()` calls do nothing until there's a new holder.
6. **Fault message wording** is my own, for example "stacker 7 lost the lift: no heartbeat within the lease". Only the stacker's id is required.
7. **Two threads claiming with the same id while another stacker holds the lift** are queued separately.

**For the motion team:** `Stacker::transfer_tray()` doesn't send heartbeats yet. Any tray move that takes longer than the lease (2 s by default) will have the lift taken away once `poll()` runs. Their heartbeat change should ship together with this one, or the machine should be configured with a lease longer than the longest move until then.