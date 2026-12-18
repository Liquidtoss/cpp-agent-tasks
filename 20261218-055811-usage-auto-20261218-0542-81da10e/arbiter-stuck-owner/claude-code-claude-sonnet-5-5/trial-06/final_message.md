I changed `LiftArbiter` to hand out the lift first come, first served, with leases, expiry recovery and checked releases. The code builds, and the existing and new tests pass in plain, ASan/UBSan and TSan builds.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`)
- **First come, first served:** `claim()` puts each blocked caller in a queue and the lift goes to the front one. A claim by the current holder returns immediately and keeps its grant.
- **Handoff:** the lift passes straight to the next waiter when it is released or expires, so a new caller can't jump the queue.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. The lease starts at the moment of grant. `heartbeat(id)` restarts it and returns true only for the holder.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed, and exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Releases:** `release()` returns `bool` and only releases for the holder. If the stacker lost the lift to expiry and hasn't called `claim()` since, it raises `LIFT_STALE_RELEASE`.
- **Fault locking:** faults are raised after the mutex is released, as CONTRIBUTING requires.
- **Unchanged:** `src/stacker.cpp` compiles and works as before.
- **Tests:** the new file covers first come, first served, lease boundaries, heartbeat, expiry handoff and stale release, using a manual clock.

**Decisions the ticket doesn't settle**
- **Re-claim by the holder:** it does not restart the lease. Only `heartbeat()` does.
- **Lease start on handoff:** it starts when the waiter is granted the lift, not when its `claim()` began.
- **Stale-release fault:** every `release()` by that stacker raises it until it calls `claim()` again. It isn't raised just once.
- **`release()` by a stacker that never held the lift:** it returns false and raises nothing.
- **Same stacker waiting twice:** each blocked `claim()` call gets its own queue entry, so `waiting()` counts both.
- **Stackers without heartbeats:** `Stacker` doesn't send heartbeats yet, so a transfer longer than the lease can lose the lift once `poll()` is running. Its later `release()` then returns false and raises `LIFT_STALE_RELEASE`. The motion team should add heartbeats, or the lease should be set longer than their longest move.