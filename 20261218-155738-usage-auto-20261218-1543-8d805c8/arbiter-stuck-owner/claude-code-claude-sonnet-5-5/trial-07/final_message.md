`LiftArbiter` now grants the lift first come, first served, and it uses leases to recover from a stacker that faults while holding it. The build is clean and both test executables pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **First come, first served:** `claim()` queues callers in the order their calls started. The lift is handed over directly on `release()` or lease expiry, so `holder()` changes at that moment. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. `FaultLog::raise()` is called after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is also raised.
- `src/stacker.cpp` and the other teams' files are untouched, and the existing `test_arbiter_basic` passes. The new tests are in `tests/test_arbiter_lease.cpp`.

**Decisions the ticket doesn't settle**
- **Motion team heartbeats:** `Stacker::transfer_tray` doesn't send heartbeats yet. Once `poll()` is running, any `move()` that takes longer than the lease (2 s by default) will lose the lift mid-move. The motion team needs to add heartbeats before `poll()` goes into the control loop.
- **Re-claim by the holder:** it does not renew the lease. Only `heartbeat()` does.
- **Stale releases:** `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again. A second release from a stacker that never lost the lift to expiry returns `false` silently.
- **A stacker waiting after it expired:** if it is queued in `claim()` again, it is no longer treated as stale.
- **`waiting()`:** it counts only stackers still queued. A stacker that has just been granted the lift but hasn't woken up yet is already excluded.
- **Wake-up:** the lease starts at the moment of the grant, not when the waiter's thread wakes.

I left the `build/` directory in the working tree. It's untracked, so delete it if you don't want it.