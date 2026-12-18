I reworked `LiftArbiter` for all five requirements. It builds and both test executables pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build. I changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_lease.cpp`. `src/stacker.cpp` is untouched and compiles as is, because it ignores the new `bool` that `release()` returns.

**Changes**
- **First come, first served.** Blocked `claim()` calls queue in the order they started. Releasing or expiring hands the lift directly to the head of the queue, so a newcomer can't jump the queue. A `claim()` by the current holder returns at once.
- **Leases.** The constructor takes `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it. `heartbeat(id)` returns `false` if `id` isn't the holder.
- **Recovery.** `poll()` takes the lift only when the holder has been silent for more than `lease`. Exactly `lease` is still valid. It then raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter. `poll()` never waits for the lift.
- **Stale releases.** `release()` returns `bool`. A call by a non-holder returns `false` and leaves the grant unchanged. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift to expiry and hasn't called `claim()` since. This should stop the wrongful release in your third report.
- **Locking.** Faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **Tests.** The new tests use a manual clock. They cover queue order, the exact-lease boundary, heartbeat, handoff on expiry, stale-release behaviour, and `poll()` with nobody holding the lift.

**Decisions the ticket doesn't settle**
- A `claim()` by the current holder doesn't restart its lease. Only `heartbeat()` does.
- A stale release is raised on every such call until the stacker claims again. It isn't limited to the first one.
- Only an expired stacker's release can raise a stale-release fault. A release by a stacker that never held the lift, or a second release after a normal one, returns `false` quietly.
- If a stacker calls `claim()` while it is already waiting (from a second thread), it gets a second queue entry. I didn't guard against it.
- The motion team's `Stacker` doesn't send heartbeats yet. Any transfer longer than the lease (2 s by default) will lose the lift once `poll()` is wired into the control loop. Heartbeats need to land first, or the lease should be set longer.
- Nothing calls `poll()` yet. Hooking it into the 100 ms loop is still to do.

I also left an untracked `build/` directory in the repo from running the tests.