I've reworked `LiftArbiter` so stackers get the lift first come, first served, a faulted holder loses it when its lease runs out, and stale releases are refused. The project builds, and both the existing test and a new one pass in the normal, AddressSanitizer and ThreadSanitizer builds.

**One thing to tell the motion team before this ships:** `src/stacker.cpp` doesn't send heartbeats yet. Until it does, any tray move longer than the lease (2 s by default) will have the lift taken away mid-move. That stacker's `release()` then returns `false` and raises `LIFT_STALE_RELEASE`. Either they add heartbeats first, or the arbiter is built with a longer lease until they do.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **Order:** each `claim()` takes a numbered ticket and joins a queue. When the lift is freed, it is handed straight to the front of the queue, so a newcomer can't grab it first. This fixes report 1.
- **Leases:** the constructor takes the lease length (default 2 s). The lease starts when the lift is granted, including when it's handed to a waiter. `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` naming the stacker and hands the lift to the next waiter. It never waits for the lift. This fixes report 2.
- **Stale releases:** `release()` now returns `bool` and does nothing unless the caller holds the lift. If the caller lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`. This fixes report 3.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. `waiting()` counts the stackers in the queue.
- I didn't touch any file another team owns, and `stacker.cpp` compiles unchanged.

**Tests** (`tests/test_arbiter_lease.cpp`, new; it uses a test clock and a fault log that calls back into the arbiter like the real console does). They cover:
- grant order with four waiters, and a third stacker not being starved by two that keep reclaiming;
- the holder claiming again without blocking;
- heartbeat results, the exact-lease boundary, and expiry with and without waiters;
- the new holder's lease starting at its grant;
- a stale release leaving the new holder alone;
- the rules for when the stale-release fault is raised;
- `poll()` not blocking.

**Decisions the ticket doesn't settle**
1. A `claim()` by the current holder doesn't restart the lease; only `heartbeat()` does.
2. A stale release raises `LIFT_STALE_RELEASE` once per lost lease. A second `release()` returns `false` silently, and so does a release by a stacker that never held the lift or already released it.
3. A stacker that loses the lift to expiry while it is again waiting in `claim()` keeps its place in the queue.
4. The lease is checked only in `poll()`. A holder that is past its lease but hasn't been polled yet can still heartbeat or release successfully.
5. `holder()` is updated at the handover, before the woken stacker's `claim()` returns.
6. The lease length isn't validated; zero or negative values aren't rejected.
7. Destroying the arbiter while stackers are still waiting isn't handled, which is the same as before.

Nothing is committed yet. The `build/` directory is left over from the test build.