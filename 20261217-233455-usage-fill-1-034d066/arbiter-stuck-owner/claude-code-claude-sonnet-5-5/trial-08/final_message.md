`LiftArbiter` now serves waiting stackers in order, expires leases and survives a stacker fault. The build is warning-free and both tests pass under the AddressSanitizer/UBSan build and the ThreadSanitizer build. I didn't run the default, non-sanitized build.

**What changed**
- **Ordering:** `claim()` queues each caller with a ticket and hands the lift over in queue order. A `claim()` by the current holder returns immediately and leaves its lease alone.
- **Leases:** The constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. A lease starts when the lift is granted.
- **`poll()`:**
  - If the holder is more than `lease` past its last grant or heartbeat, `poll()` takes the lift away and passes it to the next waiter.
  - It then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker.
  - It never blocks, and it raises the fault after dropping the lock.
- **`release()`:** It now returns `bool`. A non-holder gets `false` and the grant stays as it was. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`, again outside the lock.
- **Unchanged:** `src/stacker.cpp` still compiles and works as it is, because it ignores `release()`'s return value. I touched no files owned by other teams.
- **Tests:** The new `tests/test_arbiter_lease.cpp` uses a fake clock and covers:
  - FIFO order and re-claim by the holder;
  - the exact-`lease` boundary;
  - heartbeat;
  - expiry handing the lift to the next waiter;
  - a lease starting at grant;
  - stale and unrelated releases.

**Decisions the ticket doesn't settle**
- **Stale-release fault repeats:** Every stale `release()` raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. The fault is not raised only once.
- **Expiry with no waiters:** The lift is simply freed.
- **A stacker waiting after expiry:** If it called `claim()` again and is queued, a later `release()` gets `false` with no fault. The "claimed since" rule applies.
- **Heartbeat after expiry but before `poll()`:** It still returns `true` and saves the lease, because the stacker still holds the lift until `poll()` runs.
- **Lease on re-claim:** A holder's repeat `claim()` does not restart its lease.
- **Same stacker queued twice:** A stacker `id` blocked in `claim()` on two threads gets two separate queue entries. That case doesn't normally arise.
- **Stackers without heartbeats:** `stacker.cpp` doesn't send heartbeats yet. Any `move()` longer than the lease, 2 s by default, will lose the lift once the control loop calls `poll()`. The motion team needs to add heartbeats before `poll()` goes live.