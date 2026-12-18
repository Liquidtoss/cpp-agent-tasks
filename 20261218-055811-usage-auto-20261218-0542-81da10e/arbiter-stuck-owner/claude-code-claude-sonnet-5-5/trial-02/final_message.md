`LiftArbiter` now has first-come-first-served arbitration, leases, recovery and stale-release detection. The build is clean, and both tests pass in the normal build and under the address/undefined and thread sanitizers.

I changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. I didn't touch `src/stacker.cpp`. It still compiles and works unchanged: the constructor's new `lease` argument has a default, and ignoring the new `bool` from `release()` is fine.

- **Ordering:** `claim()` calls join a FIFO queue. The lift is handed straight to the front waiter on release or expiry, so `holder()` changes at once and a late arrival can't jump ahead. If the caller already holds the lift, `claim()` returns immediately.
- **Leases:** the lease starts at the grant, and `heartbeat(id)` restarts it. `poll()` expires the lease only when more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED`, naming the stacker, and grants the lift to the next waiter. `poll()` never blocks.
- **Releases:** `release(id)` returns `true` only for the holder. Otherwise it returns `false` and leaves the grant alone. That also fixes your report 3.
- **Faults:** both are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
- **Tests:** the new file covers FIFO order across four threads, re-claim, the exact-lease boundary, heartbeats, expiry and handoff, and stale and unknown releases. It also covers the lease starting at grant time and a stacker claiming again after expiry. It uses a fake clock.

**Decisions the ticket doesn't settle**
- A repeated `claim()` by the current holder doesn't restart its lease. Only `heartbeat()` does.
- A stacker that lost the lift to expiry stays flagged until it calls `claim()` again. Every release it makes in the meantime raises `LIFT_STALE_RELEASE`, not just the first. A `release()` from an id that never held the lift returns `false` without a fault.
- Handoff starts the new holder's lease at the moment of the grant, not when its `claim()` call started.
- A heartbeat that arrives after the lease has lapsed but before the next `poll()` still counts and rescues the lease.
- Until the motion team adds heartbeats, `Stacker::transfer_tray` will lose the lift if `move()` takes longer than 2 s and `poll()` runs. Its `release()` will then raise `LIFT_STALE_RELEASE`.