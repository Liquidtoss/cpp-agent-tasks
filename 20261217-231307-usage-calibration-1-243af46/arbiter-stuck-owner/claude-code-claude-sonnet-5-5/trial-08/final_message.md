I rewrote `LiftArbiter` for FIFO claims, leases, `poll()` recovery and stale-release detection. The build is clean and both tests pass, including a ThreadSanitizer build. I didn't run the AddressSanitizer build. `src/stacker.cpp` and the other teams' files are untouched.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **FIFO:** blocked claimers queue in the order their `claim()` calls started. `release()` and `poll()` hand the lift straight to the front of the queue, so a newly arriving `claim()` can't jump ahead. A `claim()` by the current holder returns at once and leaves the grant and its lease alone. This fixes the starvation.
- **Leases:** the constructor now takes `lease` (default 2 s), so existing two-argument callers still compile. `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` is still valid. It grants the lift to the next waiter, then raises `LIFT_LEASE_EXPIRED` naming the stacker. It never blocks.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. This fixes the case where a stacker released the lift while another was using it. If that stacker lost the lift through expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is raised. Faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
- **Tests:** `tests/test_arbiter_lease.cpp` uses a manual clock. It covers FIFO order, re-claim by the holder, the lease boundary, heartbeat, expiry and handoff, and stale-release behavior.

**Decisions the ticket doesn't settle**
- A stacker that lost the lift to expiry raises `LIFT_STALE_RELEASE` on every `release()` until it calls `claim()` again, not just the first time.
- `heartbeat()` returns `true` for the holder even if its lease has lapsed, as long as `poll()` hasn't run yet. This follows "returns `true` if `id` holds the lift".
- A release by a stacker that never held the lift, or that was released normally, returns `false` with no fault.
- Until the motion team adds heartbeats, `Stacker::transfer_tray` never sends one. Any `move()` that runs longer than the lease (2 s by default) will have the lift revoked by `poll()`. Its `release()` then raises `LIFT_STALE_RELEASE`.
- The lease is measured from the grant time on the injected `Clock`. `poll()` has to be called regularly for expiry to take effect, so a lift whose holder has faulted stays blocked if nothing calls `poll()`.

`build/` is an untracked build directory. I left it in place.