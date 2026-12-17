I've made the changes to `LiftArbiter`. The build and both test executables pass, including under ThreadSanitizer. I didn't run the AddressSanitizer/UBSan build. `Stacker` and the other teams' files are untouched. I left the `build/` directory in place and didn't commit anything.

**What changed**
- **Order of claims:** `claim()` now keeps a FIFO queue, and `release()` or lease expiry hands the lift straight to the first waiter. That order fixes the starvation. A `claim()` by the current holder returns immediately and leaves its lease alone. `waiting()` is the queue length.
- **Leases:** the constructor takes `lease` (default 2 s). A lease starts when the lift is granted, `heartbeat(id)` restarts it, and a lease of exactly `lease` is still valid.
- **Recovery:** `poll()` takes the lift from a holder whose lease has expired, raises `LIFT_LEASE_EXPIRED` naming the stacker, and grants the lift to the next waiter. It never blocks. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool` and leaves the grant unchanged if `id` isn't the holder. It also raises `LIFT_STALE_RELEASE` if `id` lost the lift to expiry and hasn't called `claim()` since. This fixes the third field report, where a stale release freed a lift someone else was using.
- **Tests:** I added `tests/test_arbiter_lease.cpp`. It covers FIFO order, re-claim, the lease boundary, heartbeats, expiry with a waiter, and stale releases.

**Decisions the ticket doesn't settle**
- **Repeated stale releases:** a stacker that lost the lift to expiry stays flagged until it calls `claim()`, so every stale release in the meantime raises the fault.
- **Release by a stacker that never held the lift:** it returns `false` with no fault, and only expiry victims get `LIFT_STALE_RELEASE`.
- **Waiter lease start:** a waiter's lease starts when `poll()` or `release()` grants it the lift, not when it queued.
- **Existing `Stacker`:** with the default 2 s lease and no heartbeats yet, a motion longer than 2 s will lose the lift once `poll()` runs. That is probably the motion team's cue to add heartbeats.
- **Duplicate waiters:** if the same id calls `claim()` from two threads at once, each call queues separately. I didn't treat that as a supported case.