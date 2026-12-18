I changed `LiftArbiter` to cover all five required behaviors. It builds, and the existing and new tests pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build. I haven't committed anything, and `build/` is left untracked.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, and the new `tests/test_arbiter_lease.cpp`)
- **First come, first served:** claims are queued in the order `claim()` was called, and each release or expiry hands the lift directly to the front of the queue. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor now takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` for the holder, `false` otherwise. A lease starts when the lift is granted.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed since the grant or last heartbeat (exactly `lease` is still valid), it takes the lift away. It then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and grants the lift to the next waiter.
- **Stale releases:** `release()` returns `bool`. A release by a non-holder returns `false` and leaves the grant unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This should address the third field report.
- **Compatibility:** `src/stacker.cpp` and the other teams' files are untouched. `stacker.cpp` still compiles, because it ignores the new `bool` from `release()`.
- **Faults and tests:** faults are raised after the lock is released, as `CONTRIBUTING.md` requires. The tests use a manual clock and cover FIFO order, re-claim, the exact-lease boundary, heartbeat, handoff on expiry, and stale or unknown releases.

**Decisions the ticket doesn't settle**
- A re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- The stale-release fault is raised on every stale `release()` until the stacker calls `claim()` again. It isn't raised only once.
- A `release()` by a stacker that never held the lift returns `false` and raises nothing.
- A stacker that has been given the lift stops counting in `waiting()` at that moment, even if its thread hasn't woken yet.
- `stacker.cpp` doesn't send heartbeats yet. A transfer that takes longer than the lease will lose the lift when `poll()` runs. The motion team needs to add heartbeats before the control loop starts calling `poll()`.