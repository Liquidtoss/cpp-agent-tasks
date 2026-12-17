I've fixed all three field reports in `LiftArbiter`. The code builds with no warnings, and both the existing test and the new one pass in normal, AddressSanitizer and ThreadSanitizer builds, five times in a row. Nothing is committed yet.

**Before rollout:** `src/stacker.cpp` doesn't send heartbeats yet. With the default 2 s lease, any tray move that holds the lift for more than 2 s will have the lift taken away by `poll()`, which raises `LIFT_LEASE_EXPIRED`. When that stacker then releases, it gets a `LIFT_STALE_RELEASE` fault. Until the motion team adds heartbeats, either deploy with a lease longer than the slowest move or ship both changes together.

**Changes**
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - **First come, first served:** stackers blocked in `claim()` wait in a queue in the order they called it. When the lift is freed (by `release()` or by lease expiry), it goes straight to the first stacker in the queue and that stacker's lease starts then. A stacker that isn't next can't take the lift in between, which fixes the starvation in report 1.
  - **New methods:** I added the lease constructor parameter and `heartbeat()`. `poll()` checks the lease and never waits for the lift; on expiry it takes the lift away and passes it on, which fixes the hang in report 2.
  - **Stale releases:** `release()` now returns `bool` and only frees the lift if the caller holds it, which fixes report 3. A stacker that lost the lift to expiry and calls `release()` before claiming again also triggers `LIFT_STALE_RELEASE`.
  - **Fault reporting:** faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.
  - **No copying:** I disabled copying, since waiting stackers point into the arbiter.
- **`tests/test_arbiter_lease.cpp` (new):** uses a fake clock to cover:
  - claim order and an immediate `claim()` by the holder;
  - `release()` and `heartbeat()` from a stacker that doesn't hold the lift;
  - the lease boundary (exactly `lease` keeps the lift, 1 ms more loses it);
  - the expiry fault and its message;
  - handing the lift to the next stacker on expiry;
  - stale releases, and that claiming again clears the stale state;
  - `poll()` returning while a stacker is waiting;
  - a fault log that calls back into the arbiter;
  - a multi-thread stress run with leases expiring.

I didn't edit any file owned by another team. `stacker.cpp` compiles unchanged and simply ignores the new return value of `release()`.

**Decisions the ticket doesn't settle**
1. A `claim()` by the current holder doesn't restart its lease; only `heartbeat()` and a new grant do.
2. A queued stacker counts as having the lift from the moment it is granted, even before its thread wakes. If its lease runs out before it wakes, `claim()` still returns, and the stacker finds out through `heartbeat()` or `release()` returning `false`.
3. Stale-release faults are raised on every stale `release()` until that stacker calls `claim()` again, not just the first time. A `release()` from a stacker that never held the lift, or a second release after a normal one, returns `false` with no fault.
4. Arbitration is per stacker ID, so two threads using the same ID count as the same stacker: if that ID holds the lift, a second thread's `claim()` returns immediately.
5. The expiry message reads `"stacker <id> lease expired; lift taken away"`, and the stale-release message reads `"stacker <id> released the lift after its lease expired"`.
6. I didn't mark `release()`'s new `bool` result `[[nodiscard]]`, so callers like `stacker.cpp` can ignore it without warnings.