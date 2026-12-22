I've changed `LiftArbiter` to fix all three field reports. It builds, and both the old basic test and the new test pass in the normal build and in the AddressSanitizer and ThreadSanitizer builds. I didn't touch any file owned by another team, and I haven't committed anything.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` takes a numbered ticket and joins a queue. When the lift is freed (by `release()` or by `poll()`), it goes straight to the front of the queue, so a stacker that releases and claims again can't jump ahead of stackers already waiting. If the holder calls `claim()` again, it returns at once and keeps its grant and current lease.
- **Leases:** the constructor takes the new `lease` argument, defaulting to 2 s. The lease starts when the lift is granted. `heartbeat(id)` restarts it if `id` is the holder and returns `false` otherwise.
- **Recovery (report 2):** `poll()` only locks briefly and never waits for the lift. If the lease has run out (more than `lease`; exactly `lease` is still valid), it records the holder as expired, gives the lift to the next waiter with a fresh lease, then raises `LIFT_LEASE_EXPIRED` after unlocking. The message is "stacker N lost the lift: no heartbeat for X ms".
- **Stale releases (report 3):** `release()` returns `bool`. If the caller isn't the holder, it returns `false` and the grant stays as it is. If that stacker lost the lift through lease expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`, again after unlocking. Calling `claim()` clears the expired status.
- `waiting()` is now the length of the queue.
- `src/stacker.cpp` compiles and works unchanged; it just ignores the new `bool` from `release()`.

**`tests/test_arbiter_lease.cpp` (new)** uses a fake clock and a fault log that reads back from the arbiter inside `raise()`, so a fault raised while the lock is held would deadlock the test. It covers:
- waiters getting the lift in claim order, and a stacker that claims again going behind them
- a repeat `claim()` by the holder not blocking or restarting the lease
- heartbeats from the holder versus other stackers
- the exact-lease boundary
- `poll()` handing the lift to the next waiter with a fresh lease
- stale releases: returning `false`, the fault, and the grant staying put
- a release from a stacker whose lease never expired raising no fault
- a fresh `claim()` clearing the stale status
- a 4-thread `Stacker` stress test checking no two stackers use the lift at once

## Decisions the ticket doesn't settle
1. **Only `poll()` ends a lease.** A `heartbeat()` or `release()` from the holder after the lease has run out but before the next `poll()` still succeeds, and the heartbeat restarts the lease. Since the control loop runs every 100 ms, a lease can run up to about `lease` + 100 ms.
2. **`LIFT_STALE_RELEASE` is raised on every stale release,** not just the first, until that stacker calls `claim()` again. This follows the ticket's wording literally.
3. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does.
4. **A stacker whose lease expired while it waited can re-queue.** If it calls `claim()` while still waiting, it takes a new place at the back of the queue.
5. **Motion team heads-up:** until they add heartbeats, any `transfer_tray` whose move takes longer than the lease (2 s by default) will lose the lift once `poll()` runs. That raises `LIFT_LEASE_EXPIRED`, and their later `release()` raises `LIFT_STALE_RELEASE`. They should know this before the control loop starts calling `poll()`.
6. I didn't mark `release()` `[[nodiscard]]`, because that would make `src/stacker.cpp` produce warnings.