I changed `LiftArbiter` to cover all five requirements. It builds and both tests pass in the plain, address+UB and thread-sanitizer builds. The changes are in `include/lift/arbiter.hpp` and `src/arbiter.cpp`, plus a new test file, `tests/test_arbiter_lease.cpp`. `stacker.cpp` and the other teams' files are untouched, and the existing `Stacker` code compiles and works as before. It ignores the new `bool` that `release()` returns.

**What changed**
- **First come, first served:** blocked `claim()` calls queue in the order they started. A release or expiry hands the lift straight to the front of the queue, so a newcomer can't jump ahead. `waiting()` is the queue length. A `claim()` by the current holder returns at once.
- **Leases:** the constructor takes the lease length (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A non-holder's release changes nothing, which fixes the "released while another stacker was using it" report. If the caller lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.

**Tests**
The new tests cover queue order with five waiters, re-claim by the holder and non-holder release, and lease timing (exactly `lease` is valid, a heartbeat restarts it, a new grant starts a fresh lease). They also cover expiry handing the lift to a waiter, the fault messages, stale-release behaviour, and `poll()` on a free lift or with no waiters.

**Decisions the ticket doesn't settle**
- A holder's repeated `claim()` doesn't restart its lease. Only `heartbeat()` does.
- `LIFT_STALE_RELEASE` is raised on every stale release until that stacker calls `claim()` again, not just the first one. A `claim()` that is still waiting also clears the stacker's "lost the lift" mark.
- If the lease expires and nobody is waiting, the lift becomes free.
- The new `Stacker` code doesn't send heartbeats yet. Until the motion team adds them, any transfer that holds the lift longer than the lease (2 s by default) will have the lift taken away by `poll()` and raise a fault.