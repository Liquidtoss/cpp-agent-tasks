`LiftArbiter` now serves claims in order, expires leases and rejects stale releases. The build and both tests pass, including a ThreadSanitizer build. I left the changes uncommitted.

## Changes
- **First come, first served:** `claim()` queues blocked callers in a FIFO list. When the lift is freed it goes straight to the head of the queue, so a new caller can't jump ahead. A `claim()` by the current holder returns at once and keeps its grant and lease.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift once more than `lease` has passed. Exactly `lease` is still valid. It grants the lift to the next waiter, then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. `poll()` never blocks, and faults are raised outside the lock.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Untouched files:** `src/stacker.cpp` is unchanged and compiles. It ignores the new return value and never sends heartbeats. Until the motion team adds them, a stacker whose `move()` runs longer than the lease will lose the lift.
- **Tests:** new file `tests/test_arbiter_lease.cpp`, using a fake clock and fault log. It covers claim order, re-claim by the holder, the lease boundary, heartbeats, expiry and hand-off, both fault codes, and stale releases.

## Decisions the ticket doesn't settle
- A heartbeat on an expired lease still returns `true` until `poll()` actually takes the lift.
- Once a stacker loses the lift through expiry, every later `release()` from it raises `LIFT_STALE_RELEASE` until it calls `claim()` again. The fault isn't raised only once.
- Any `claim()` call by a stacker clears its "lost the lift" mark, including calls that block.
- If a stacker's id is already waiting in the queue and it calls `claim()` again, each call gets its own place in the queue.
- `waiting()` counts only the blocked callers, not the holder.