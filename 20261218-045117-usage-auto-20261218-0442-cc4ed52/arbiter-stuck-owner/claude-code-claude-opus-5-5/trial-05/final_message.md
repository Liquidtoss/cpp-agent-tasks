I've changed `LiftArbiter` to do all five things the ticket asks for. It builds without warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. Each suite also passed 20 repeated runs. I didn't edit any file another team owns, and I haven't committed anything.

## Changes
**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** each `claim()` that has to wait joins a queue. When the lift is freed (by `release()` or by `poll()` after a lease runs out), it goes straight to the stacker at the front of the queue. This fixes the starvation in report 1: a stacker that releases and immediately claims again can no longer jump ahead of stackers already waiting. If the queue is empty and the lift is free, `claim()` takes it at once. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes a lease length, defaulting to 2 s. A lease starts when the lift is granted. `heartbeat(id)` returns `true` and restarts the lease only if `id` holds the lift.
- **Recovery:** `poll()` takes the lift away only when more than the lease has passed (exactly the lease is still valid). It then hands the lift to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with the stacker's id in the message. It only takes the arbiter's own short internal lock, so it never waits for the lift.
- **Stale releases:** `release()` returns `bool`. It returns `false` and leaves the grant alone if the caller doesn't hold the lift. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift through lease expiry and hasn't called `claim()` since. This covers reports 2 and 3.
- Both faults are raised after the lock is released, as `CONTRIBUTING.md` requires. `waiting()` returns the number of stackers still queued in `claim()`.
- `src/stacker.cpp` compiles unchanged: it ignores the new return value of `release()`.

**`tests/test_arbiter_lease.cpp` (new)** uses a hand-driven clock and a fault log that calls back into the arbiter from `raise()`. It covers:
- waiters getting the lift in the order they claimed;
- a stacker that releases and claims again not getting ahead of a waiting stacker;
- the holder claiming again;
- heartbeats, including that exactly the lease is still valid and 1 ms more is not;
- expiry handing the lift to the next waiter, whose new lease starts at that grant;
- stale releases, double releases, and releases by a stacker that never held the lift;
- mutual exclusion holding across 4 `Stacker`s × 200 transfers each.

## Decisions the ticket doesn't settle
1. **A holder's repeat `claim()` doesn't restart the lease.** Only `heartbeat()` restarts it.
2. **The stale-release fault keeps firing.** Every stale `release()` raises the fault until that stacker calls `claim()` again. A `release()` by a stacker that simply isn't the holder, and never lost the lift to expiry, returns `false` with no fault.
3. **A stacker that loses its lease is not put back in the queue.** It has to call `claim()` again.
4. **Duplicate ids are not rejected.** If two threads claim with the same waiting id, each gets its own place in the queue.
5. **The lease is enforced only by `poll()`.** If nobody calls `poll()`, an expired holder keeps the lift: `holder()` and `heartbeat()` don't check the time themselves. A late heartbeat before the next `poll()` will keep the lease alive, which is up to 100 ms of grace.
6. **Rare edge case:** if a granted waiter's lease expires before its thread wakes up, its `claim()` still returns even though it no longer holds the lift. With a 2 s lease and a 100 ms loop this is unlikely.
7. **Motion team's open item:** until they add `heartbeat()` calls to `Stacker`, any transfer that holds the lift for more than the lease (default 2 s) will be revoked by `poll()` and the lift handed to the next stacker. The default must be longer than the slowest transfer, or the heartbeats need to ship first.