`LiftArbiter` now serves claims first come, first served and has leases, `heartbeat()` and `poll()`. `release()` now returns `bool` and flags stale releases. It builds without warnings. The old test and the new one pass in normal, AddressSanitizer/UBSan and ThreadSanitizer builds. I didn't edit `src/stacker.cpp` or any other team's file. It compiles unchanged, because it ignores `release()`'s return value and the new constructor argument has a default.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **FIFO:** Waiters sit in a queue, and a grant goes straight to the front waiter. A newly arriving `claim()` can't jump ahead of a waiter. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** The constructor takes `lease`, defaulting to 2 s. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid). It hands the lift to the next waiter and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. It never blocks.
- **Stale releases:** `release()` returns `true` and hands over the lift only for the holder. Otherwise it returns `false` and leaves the grant unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes the report where a restarted stacker released someone else's grant.
- **Faults:** Faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **Tests:** The new `tests/test_arbiter_lease.cpp` uses a manual clock. It covers FIFO order, the immediate re-claim, the exact-lease boundary, heartbeats, expiry with and without waiters, the fault messages, and stale and non-holder releases.

**Decisions the ticket doesn't settle**
- A re-`claim()` by the holder doesn't restart its lease. Only `heartbeat()` does.
- The lease clock starts at the moment of hand-off, not when the waiter's thread wakes up.
- A stacker marked as expired is cleared by its next `claim()` call, even if that call has to wait. A second `release()` after the first stale one raises another fault, as long as no `claim()` came in between.
- A `release()` by a stacker that never held the lift, or one that is still queued, returns `false` with no fault.
- **Heartbeat gap:** `stacker.cpp` doesn't send heartbeats yet. Until the motion team adds them, any hold longer than the lease will expire if `poll()` runs. That includes the default 2 s lease.