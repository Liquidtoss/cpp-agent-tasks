I changed `LiftArbiter` to hand the lift out first come, first served, with leases, `poll()` recovery and stale-release detection. It builds, and the existing test plus the new `tests/test_arbiter_lease.cpp` pass. They also pass under ThreadSanitizer. I didn't touch `src/stacker.cpp` or any other team-owned file. `build/` is an untracked build directory, so don't commit it.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **Ordering:** blocked `claim()` calls go into a FIFO queue, and the lift is handed to the front waiter directly on release or expiry. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns whether `id` holds the lift. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift when more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** all faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.

**Decisions the ticket doesn't settle**
- A holder's repeat `claim()` doesn't restart its lease. Only `heartbeat()` does.
- Repeated stale releases each raise the fault, until that stacker calls `claim()` again.
- The default 2 s lease is a problem for the current `stacker.cpp`, which never sends heartbeats. Any transfer longer than 2 s will lose the lift once `poll()` is running. Motion needs to add heartbeats before `poll()` goes live.
- The same id can queue twice if it calls `claim()` from two threads. Each call is its own queue entry.
- A stacker that is waiting in `claim()` while its earlier lease has expired is treated as claiming again, so its stale marker is cleared.