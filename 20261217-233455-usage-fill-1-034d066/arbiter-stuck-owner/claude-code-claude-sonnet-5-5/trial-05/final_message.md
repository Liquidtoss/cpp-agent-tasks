I changed `LiftArbiter` to meet the ticket and added `tests/test_arbiter_lease.cpp`. It builds without warnings, and both the existing test and the new one pass in plain, ASan+UBSan and TSan builds. `src/stacker.cpp` and the other teams' files are untouched.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **First come, first served:** blocked `claim()` calls wait in a queue and get the lift in the order they started. A `claim()` by the current holder returns at once and keeps its grant. `waiting()` is the queue length.
- **Leases:** the constructor now takes `lease` (default 2 s), so existing two-argument callers still compile. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **`poll()`:** it takes the lift once more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`release()`:** it now returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is also raised. This should cover report 3, where a stacker released the lift while another was using it.
- **Tests:** the new file covers FIFO order, re-claim by the holder, the exact-lease boundary, heartbeats, expiry with and without waiters, the stale-release fault, and release by a stranger.

**Decisions the ticket doesn't settle**
- **Existing `stacker.cpp` and leases:** `Stacker` never heartbeats and ignores `release()`'s return value. Any `move()` that takes longer than the lease (2 s by default) will be revoked once `poll()` runs, and `Stacker` will then raise `LIFT_STALE_RELEASE` when it calls `release()`. This stays true until the motion team adds heartbeats. Operations may want a longer lease in the meantime.
- **Re-claim on a lost lease:** `claim()` always clears a stacker's "lost the lift" mark. A stacker that lost its lease and calls `claim()` again queues like any other.
- **Repeated stale releases:** each stale `release()` raises the fault again, until that stacker calls `claim()`.
- **Handoff lease:** when `release()` or `poll()` passes the lift on, the new holder's lease starts at that moment, not when its thread wakes.
- **Waiter count at handoff:** a waiter stops counting in `waiting()` as soon as it is granted the lift, even if its thread hasn't woken yet.
- **Faulted waiters:** a stacker that faults while queued in `claim()` is not removed from the queue. It will still be granted the lift and then lose it to lease expiry.
- **Duplicate waiters:** a second thread claiming with an id that is already waiting gets its own queue entry.