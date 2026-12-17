I changed `LiftArbiter` to hand the lift out first come, first served, with leases, `poll()` recovery and stale-release detection. The build is clean and both tests pass in plain, AddressSanitizer/UBSan and ThreadSanitizer builds. I didn't touch `src/stacker.cpp` or any other file `CONTRIBUTING.md` lists as owned by another team. The new `tests/test_arbiter_lease.cpp` covers FIFO order, the exactly-`lease` boundary, heartbeats, expiry, stale releases and `poll()` with no waiters.

## What changed
- **First come, first served:** blocked `claim()` calls wait in a queue. `release()` or `poll()` passes the lift straight to the front waiter, so nobody can jump the queue. This fixes the starvation. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes `lease` (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it. It returns `true` only for the holder.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter, and then raises `LIFT_LEASE_EXPIRED` naming the stacker. The fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant stays as it was. If that stacker lost the lift to expiry and hasn't claimed since, `release()` also raises `LIFT_STALE_RELEASE`. This stops a restarted stacker from releasing someone else's grant.
- **`waiting()`:** it now returns the length of the queue.
- **`stacker.cpp`:** it still compiles and works unchanged, because `release()` returning `bool` doesn't affect its call.

## Decisions the ticket doesn't settle
- A re-claim by the current holder leaves the lease as it is; it doesn't restart it.
- The "lost the lift to expiry" flag is cleared only by a later `claim()` from that stacker. Every stale `release()` before then raises another `LIFT_STALE_RELEASE`.
- A `release()` by a stacker that is still queued in `claim()` returns `false` with no fault.
- A holder whose lease has run out but hasn't been polled yet still gets `true` from `heartbeat()` and `release()`. Expiry only happens inside `poll()`.
- Calling `claim()` for the same id from two threads at once isn't supported.

Until the motion team adds heartbeats, any hold longer than 2 s (the default lease) will expire on the next `poll()`. They should add the heartbeats before this ships, or the lease should be set longer than their worst-case `move()` time.

I didn't commit anything.