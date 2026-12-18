I've reworked `LiftArbiter` to fix all three field problems. The build has no warnings, and the existing test and my new one pass in normal, ASan/UBSan and TSan builds. The new test also passed 30 repeated runs under TSan. I edited only `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_fifo_lease.cpp`. Nothing is committed.

## Changes
- **First come, first served (problem 1):** each waiting `claim()` gets a numbered ticket and joins a queue. `release()` and `poll()` hand the lift straight to the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of the others. A `claim()` from the current holder returns at once and keeps its grant.
- **Leases and recovery (problem 2):** the constructor takes a `lease` argument, defaulting to 2 s, so existing callers still compile. A lease starts when the lift is granted, and `heartbeat()` restarts it. `poll()` checks for `elapsed > lease`, so exactly `lease` is still valid. When a lease has run out, `poll()` raises `LIFT_LEASE_EXPIRED` naming the stacker and hands the lift to the next waiter. It never waits for the lift.
- **Stale releases (problem 3):** `release()` returns `bool` and only frees the lift if the caller holds it. A stacker that lost the lift to lease expiry and hasn't called `claim()` since also raises `LIFT_STALE_RELEASE`.
- **Faults:** both are raised only after the lock is released, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter to check this.
- **`waiting()`:** now returns the queue length.
- **`stacker.cpp`:** unchanged and still works. It ignores `release()`'s new return value, so I did not mark it `[[nodiscard]]`, which would cause a warning there.

**Tests** cover: claim order with four waiters, no queue-jumping on an immediate re-claim, the exact lease boundary, heartbeats, recovery from a stuck holder, stale versus plain wrong releases, `Stacker` with leases, and a stress test with six stackers and a live poller.

## Decisions the ticket doesn't settle
1. **The holder's repeat `claim()` does not restart the lease.** Only `heartbeat()` does. The ticket says the call keeps its grant; I read that as keeping the current lease too.
2. **Wrong releases that aren't stale raise no fault.** A double release, or a release by a stacker that never held the lift, just returns `false`. Only post-expiry releases raise `LIFT_STALE_RELEASE`, and they raise it every time until that stacker calls `claim()` again.
3. **A zero or negative lease is rejected:** the constructor throws `std::invalid_argument`.
4. **Expiry before the waiter wakes:** if the next stacker's lease expires before its thread wakes up, its `claim()` still returns but it no longer holds the lift. That is the same as being granted the lift and then losing it.
5. **Rollout risk:** `Stacker` doesn't send heartbeats yet, so any tray move longer than the lease (2 s by default) will now lose the lift with `LIFT_LEASE_EXPIRED`. The motion team's `release()` afterwards will then raise `LIFT_STALE_RELEASE`. Before this ships, either the motion team adds heartbeats or the machine is built with a lease longer than the longest move.
6. **Wake-ups:** a handoff wakes every waiting thread and only the one that was granted the lift proceeds. That costs little with a handful of stackers.