`LiftArbiter` now has first-come-first-served claims, leases, `poll()` recovery and stale-release detection. The build is clean, and the existing test and my new `tests/test_arbiter_lease.cpp` both pass, in a normal build and under ThreadSanitizer. I didn't edit `src/stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` or the basic test.

## What changed
- **First come, first served:** blocked claimers wait in a queue and get the lift in the order their `claim()` calls started. A `claim()` by the current holder returns immediately and keeps the grant without renewing the lease.
- **Hand-off:** when a stacker releases the lift or loses it to expiry, the lift goes straight to the next waiter in the same locked step. A newly arriving claimer can't jump the queue.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` returns `true` and restarts the lease if `id` holds the lift, and `false` otherwise. A lease starts when the lift is granted.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter, and raises `LIFT_LEASE_EXPIRED` naming the stacker. Exactly `lease` is still valid.
- **Stale releases:** `release()` returns `bool`. It returns `true` and hands the lift on if `id` held it, and `false` with no change otherwise. It also raises `LIFT_STALE_RELEASE` if `id` lost the lift to expiry and hasn't called `claim()` since.
- **Faults:** both faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Tests:** the new tests cover FIFO order with four waiters, the exact-lease boundary, heartbeat, expiry hand-off, stale release, and `poll()` on a free lift.

## Decisions the ticket doesn't settle
- **`waiting()` after a grant:** a stacker that has been granted the lift but hasn't yet woken from `claim()` is no longer counted as waiting.
- **Repeated stale releases:** every `release()` by an expired stacker raises `LIFT_STALE_RELEASE` until it calls `claim()` again. Unrelated releases by stackers that never held the lift return `false` quietly.
- **Stacker lease expiry:** `Stacker::transfer_tray` doesn't send heartbeats. A `move()` that takes longer than the lease (2 s by default) can lose the lift if `poll()` is running, until the motion team adds heartbeats. Deployments may want a longer lease until then.
- **Duplicate claims:** two threads claiming with the same id at once each get their own queue entry. I didn't add handling for that.
- **Expiry bookkeeping:** the record of expired stackers is a set of ids. It stays small because it is bounded by the number of stacker ids, and `claim()` clears an entry.

I left the `build/` directory in place. It's untracked.