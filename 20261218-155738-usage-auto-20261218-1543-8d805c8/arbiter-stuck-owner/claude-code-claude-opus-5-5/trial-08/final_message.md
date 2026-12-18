I've made the LIFT-214 changes to `LiftArbiter` and added a new test file. Everything builds with no warnings, and both tests pass in the normal, AddressSanitizer and ThreadSanitizer builds, each repeated 30 times. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_lease.cpp`. `src/stacker.cpp` and the other files owned by other teams are untouched, and I haven't committed anything.

**Before you deploy:** `Stacker::transfer_tray()` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move that takes longer than the lease (2 s by default) loses the lift, raises `LIFT_LEASE_EXPIRED`, and its `release()` then raises `LIFT_STALE_RELEASE`. The motion team's heartbeat work should ship before `poll()` is wired in, or the lease should be set longer than the slowest move until then.

**Changes**
- **First come, first served:** each blocked `claim()` joins a queue in call order. When the lift is released or a lease expires, it goes straight to the oldest waiter. Before, every freed-up stacker raced for the lift, which caused report 1.
- **Leases:** the constructor takes a `lease` argument (default 2 s). The lease starts at every grant, including a handoff. `heartbeat(id)` restarts it if `id` holds the lift and returns `false` otherwise.
- **Recovery (`poll()`):** if more than `lease` has passed, it takes the lift away, records the stacker as expired, hands the lift to the next waiter, and then raises `LIFT_LEASE_EXPIRED` naming the stacker. Exactly `lease` is still valid. It only takes the mutex briefly and never waits for the lift. This fixes report 2.
- **Stale releases:** `release()` now returns `bool`. A release by anyone other than the holder returns `false` and changes nothing, which fixes report 3. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. Faults are always raised after the lock is released.
- **`waiting()`** counts the stackers queued in `claim()`.
- **Tests:** the new file covers:
  - claim order with five waiters
  - three stackers competing, with a check that two never hold the lift at once
  - a holder calling `claim()` again
  - heartbeats keeping the lease
  - the exact-lease boundary
  - expiry handing off to the next waiter, and the new holder's lease starting from its own grant
  - a stale release not disturbing the current holder
  - releases by non-holders and double releases
  - `claim()` clearing the expired state
  - `poll()` not blocking while claims are queued

  The test fault log calls back into `holder()` to confirm no fault is raised while the lock is held.

**Decisions the ticket doesn't settle**
1. A `claim()` by the current holder doesn't restart its lease; only `heartbeat()` does.
2. A release by a stacker that never held the lift (or a second release) returns `false` without raising a fault. Only releases after an expiry raise `LIFT_STALE_RELEASE`.
3. A stacker stays marked as expired until it calls `claim()` again, so repeated stale releases each raise the fault.
4. If two `claim()` calls with the same id are both waiting, each queues separately and gets the lift in turn.
5. A stacker whose turn has come no longer counts in `waiting()`, even before its `claim()` call has actually returned.
6. A zero or negative lease isn't rejected. It simply means any `poll()` after the clock moves forward takes the lift away.
7. I didn't add `[[nodiscard]]` to `release()`, so the motion team's code, which ignores the return value, compiles without new warnings.
8. Fault messages read like "stacker 7 did not renew its lift lease; lift taken away". Change the wording if the operator console has a style.