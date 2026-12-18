I changed `LiftArbiter` to fix all three LIFT-214 problems. The code builds with no warnings, and both tests pass in normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 20 more times under ThreadSanitizer with no failures. Nothing is committed yet.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (problem 1):** blocked `claim()` calls wait in a queue. When the lift is released or a lease expires, it goes straight to the first stacker in the queue. Before, the lift was simply freed and any stacker could grab it, so busy stackers got it again and again while one waited. A `claim()` arriving while the lift is free but stackers are queued joins the back of the queue. A `claim()` by the stacker that already holds the lift returns immediately.
- **Leases and recovery (problem 2):** the constructor takes the new `lease` argument (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it. If more than `lease` has passed, `poll()` takes the lift away, raises `LIFT_LEASE_EXPIRED` ("stacker N lost the lift: no heartbeat within X ms"), and gives the lift to the next stacker in the queue. `poll()` only takes the internal lock briefly and never waits for the lift.
- **Stale releases (problem 3):** `release()` returns `bool` and does nothing unless the caller holds the lift. If a stacker lost the lift through lease expiry and hasn't called `claim()` since, its `release()` also raises `LIFT_STALE_RELEASE`.
- `waiting()` returns the length of the queue. As `CONTRIBUTING.md` requires, faults are always raised after the lock is released.
- `src/stacker.cpp` and every file owned by another team are untouched. `Stacker` still compiles because it ignores `release()`'s return value.

**`tests/test_arbiter_lease.cpp` (new)** uses a fake clock and a fault log that calls back into the arbiter from `raise()`. It covers:
- the order stackers get the lift, including that a stacker that just released can't grab it back
- a holder calling `claim()` again
- `heartbeat()` results
- a lease of exactly `lease` still being valid, and expiry 1 ns later
- the fault codes and messages
- the lift passing to the next stacker after an expiry, with a fresh lease
- stale and non-stale failed releases
- three unmodified `Stacker`s doing 600 transfers in parallel

## Decisions the ticket doesn't settle
1. **A holder calling `claim()` again doesn't restart its lease.** I read "keeps its grant" as keeping the original grant time; only `heartbeat()` restarts the lease.
2. **A queued stacker can't drop out.** If a stacker faults while waiting in `claim()`, it keeps its place and will be granted the lift later. With no heartbeats it then loses it on the next `poll()` after the lease runs out. `release()` by a stacker that is only waiting returns `false`.
3. **Stale-release faults repeat.** Every stale `release()` raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again, not just the first one.
4. **A failed release by any other non-holder raises no fault.** Only the stale case is reported, and the call just returns `false`.
5. **Duplicate stacker IDs:** if two threads use the same ID, each still gets its own place in the queue.
6. **The lease starts when the lift is granted, not when `claim()` was called,** so a stacker that waited a long time still gets a full lease.

## Needs action from the motion team
`Stacker::transfer_tray` doesn't send heartbeats yet. Any move that takes longer than the lease (2 s by default) will have the lift taken away by `poll()`, and the stacker's `release()` afterwards will raise `LIFT_STALE_RELEASE`. Until the motion team adds heartbeats, either set the lease longer than the slowest move or make sure moves finish well within it.