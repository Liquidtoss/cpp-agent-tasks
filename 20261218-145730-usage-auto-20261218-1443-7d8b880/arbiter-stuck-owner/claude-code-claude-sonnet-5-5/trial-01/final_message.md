I've changed `LiftArbiter` to do all five things in the ticket. It builds, and `test_arbiter_basic` and the new `test_arbiter_lease` pass, including under ThreadSanitizer.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`)
- **First come, first served:** blocked `claim()` calls are queued in the order they started. A `claim()` by the current holder returns immediately and leaves the grant and lease alone.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` now returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is also raised.
- **Files I left alone:** `src/stacker.cpp` and the shared basic test are unchanged and still pass.

**Decisions the ticket doesn't settle**
- **Stacker lease expiry:** `Stacker::transfer_tray` never sends heartbeats yet. Any `move()` that runs longer than the lease, while `poll()` is running, loses the lift. Its `release()` then raises `LIFT_STALE_RELEASE`. This is the intended behavior until the motion team adds heartbeats. They may want to know about it, because the 2 s default could fire on slow moves.
- **Expiry check:** a lease is only checked when `poll()` runs. Until then an overdue holder keeps the lift. A `heartbeat()` or `claim()` by that holder in that gap keeps it, and a `heartbeat()` also restarts the lease.
- **`waiting()` count:** a waiter leaves the count at the moment it is granted the lift, even if its thread hasn't woken up yet.
- **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
- **Stackers that never held the lift:** a `release()` from one returns `false` and raises no fault.
- **Same ID in two threads:** the same `StackerId` blocked in two threads at once isn't treated specially. Each call just gets its own place in the queue.
- **`build/` directory:** `build/` is untracked and not ignored; I left it in place.