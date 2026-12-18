`LiftArbiter` now serves stackers first come, first served and puts leases on the lift. It also recovers when a stacker faults while holding the lift. The build is clean, and both the existing test and my new one pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`):
- **Ordering:** Blocked `claim()` calls go into a FIFO queue, and `release()` or an expired lease hands the lift straight to the front of it. A `claim()` by the current holder returns immediately and keeps its grant. `waiting()` is the queue length.
- **Leases:** The constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed since the grant or last heartbeat, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker and grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Locking:** Faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
- **Compatibility:** `src/stacker.cpp` is unchanged and still compiles. It ignores the new `bool` from `release()`.

**Decisions the ticket doesn't settle:**
- **Repeated stale releases:** The "lost the lift to expiry" flag stays set until that stacker calls `claim()`. So repeated stale `release()` calls each raise `LIFT_STALE_RELEASE`.
- **Holder re-claiming:** A re-`claim()` by the holder doesn't restart its lease. It must call `heartbeat()`.
- **Expired but not yet polled:** Until `poll()` runs, the old holder still counts as holder. Its `release()` and `heartbeat()` succeed, and its `claim()` returns immediately.
- **Waiting stackers:** Waiting in `claim()` doesn't count as a heartbeat, and a waiter has no timeout.
- **Stacker without heartbeats:** `stacker.cpp` has no heartbeats yet, so any `move()` that runs longer than the lease will lose the lift. The default is 2 s, so the motion team needs to add heartbeats or raise the lease.
- **Same stacker twice:** If one id calls `claim()` from two threads, each call gets its own place in the queue. I didn't design for that case beyond keeping it from crashing.
- **Unrecorded faults:** A holder that faults and is never expired because `poll()` isn't running will still hang the line. The 100 ms control loop has to call `poll()`.