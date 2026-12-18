I changed `LiftArbiter` to hand the lift out first come, first served, with leases, `heartbeat()`, `poll()` and a bool-returning `release()`. The build is clean and both tests pass under the address/undefined and thread sanitizers. I made no commit.

**What changed**
- **Order:** `claim()` calls that block are queued, and `release()` or an expired lease passes the lift straight to the oldest waiter. A new claimer can't jump ahead of the queue when the lift is free. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases:** the constructor takes `lease`, which defaults to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it for the holder and returns `false` for anyone else.
- **Recovery:** `poll()` never blocks. If the holder's lease is more than `lease` old (exactly `lease` is still valid), it takes the lift away and grants it to the next waiter. It then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker.
- **Stale releases:** `release()` returns `true` only for the holder. For anyone else it returns `false` and changes nothing. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift to expiry and hasn't called `claim()` since.
- **Locking:** faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **Compatibility:** `src/stacker.cpp` is untouched and compiles as is. `release()` now returns `bool`, which it ignores.
- **Tests:** the new `tests/test_arbiter_lease.cpp` uses a fake clock and covers FIFO order, re-claim, the exact-lease boundary, heartbeat, expiry handoff, the new lease starting at grant, both stale-release cases, and `claim()` clearing the stale marker.

**Decisions the ticket doesn't settle**
- `LIFT_STALE_RELEASE` is raised once per expiry. After it fires, a repeat `release()` from that stacker returns `false` with no fault, unless the stacker loses the lift again.
- A stacker that never held the lift and calls `release()` gets `false` and no fault.
- A heartbeat that arrives after the lease has run out but before `poll()` runs still succeeds, because the stacker is the holder until `poll()` takes the lift.
- If the same stacker id calls `claim()` from two threads, each call gets its own queue entry.
- Until the motion team adds heartbeats, `Stacker::transfer_tray` never sends one. Any transfer that runs longer than the lease (2 s by default) will lose the lift once the control loop calls `poll()`. They may want to know that before they integrate.