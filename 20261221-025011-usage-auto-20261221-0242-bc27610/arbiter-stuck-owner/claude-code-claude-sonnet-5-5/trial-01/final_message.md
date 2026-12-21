`LiftArbiter` now serves claims first come, first served, takes the lift back from a holder whose lease has expired, and rejects stale releases. The code builds without warnings, and the existing test and the new `tests/test_arbiter_lease.cpp` pass in a plain build, a ThreadSanitizer build and an AddressSanitizer/UBSan build.

**What changed (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)**
- **FIFO:** Each `claim()` takes a ticket in a queue, and the lift is granted in ticket order. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** The constructor is now `LiftArbiter(clock, faults, lease = 2s)`, so the motion team's two-argument calls still compile. `heartbeat(id)` restarts the lease and returns true only for the holder. The lease starts at grant time.
- **Recovery:** `poll()` never blocks. If the holder's lease has run out (more than `lease`, so exactly `lease` is still valid), it takes the lift away and grants it to the next waiter. It raises `LIFT_LEASE_EXPIRED` with a message that names the stacker.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, `release()` also raises `LIFT_STALE_RELEASE`. This should stop the case in report 3, where a stacker's late release freed someone else's grant.
- **Faults and locking:** Both faults are raised after unlocking, as `CONTRIBUTING.md` requires.
- **Untouched files:** `src/stacker.cpp` and the other teams' files are unchanged.

**Tests:** The new tests cover FIFO order, the lease boundary, heartbeat, expiry hand-over, stale and unknown releases, and the fault message. They use a fake clock.

**Decisions the ticket doesn't settle**
- A repeat `claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- Expiry only happens inside `poll()`. If a lease has run out but `poll()` hasn't run yet, the holder's `heartbeat()` and `release()` still succeed.
- `LIFT_STALE_RELEASE` is raised on every such release until that stacker calls `claim()` again, not just the first.
- A stacker that releases without ever holding the lift, and wasn't expired, gets `false` and no fault.
- **Stackers that don't heartbeat:** `src/stacker.cpp` doesn't call `heartbeat()` yet. Any transfer that runs longer than the 2 s default lease will now be cut off, raising `LIFT_LEASE_EXPIRED` and then `LIFT_STALE_RELEASE` when it finishes. Either the motion team adds heartbeats first, or the lease needs a longer value at the construction site.
- A stacker waiting in `claim()` keeps waiting if it never reaches the front, and `poll()` does not remove it.