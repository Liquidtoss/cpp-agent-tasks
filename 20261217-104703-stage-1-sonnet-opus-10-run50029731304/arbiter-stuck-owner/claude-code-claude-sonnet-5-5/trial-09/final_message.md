I've changed `LiftArbiter` to hand out the lift in arrival order, expire leases, and flag stale releases. The build is clean and both test executables pass in the normal, ThreadSanitizer and AddressSanitizer/UBSan builds. I didn't touch `stacker.cpp` or any other team-owned file.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`)
- **First come, first served:** blocked `claim()` calls wait in a queue, and a release or expiry hands the lift directly to the next waiter, so nobody can jump the queue. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor now takes `lease` (default 2 s). `heartbeat(id)` returns `true` and restarts the lease for the holder, and `false` for anyone else. A lease starts at grant.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Releases:** `release()` returns `bool`. A non-holder gets `false` with the grant unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults and `waiting()`:** faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires. `waiting()` is the number of stackers blocked in `claim()`.
- **Tests:** the new tests cover arrival order, the exactly-`lease` boundary, heartbeat, expiry handoff and stale release. They use a manual clock.

**Decisions the ticket doesn't settle**
- **Motion code still expires:** `Stacker::transfer_tray` doesn't send heartbeats yet. Any `move()` that runs longer than the lease (2 s by default) will lose the lift and then trigger `LIFT_STALE_RELEASE`. The motion team needs to add heartbeats, or you could set a longer lease until they do.
- **Re-claim doesn't extend the lease:** a repeat `claim()` by the holder keeps the grant but doesn't restart the lease.
- **Repeated stale releases:** every stale `release()` raises the fault again until that stacker calls `claim()`. A `release()` by a stacker that never held the lift, or by one that is still waiting, returns `false` with no fault.
- **No queue-jumping on expiry:** when a lease expires, the lift goes straight to the next waiter in the queue. It never falls back to a free-for-all.
- **Duplicate waiters:** two concurrent `claim()` calls with the same id from different threads count as two separate queue entries. I didn't guard against that.