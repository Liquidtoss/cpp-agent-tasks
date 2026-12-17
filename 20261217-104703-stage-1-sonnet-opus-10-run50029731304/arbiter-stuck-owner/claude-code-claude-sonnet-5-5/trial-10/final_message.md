`LiftArbiter` now serves claims in order, expires leases, recovers from a faulted holder and rejects stale releases. It builds without warnings, and both the existing test and my new one pass. I ran them in plain, ASan/UBSan and TSan builds, but only once each.

## Changes

I changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. `src/stacker.cpp`, `tests/test_arbiter_basic.cpp` and the other protected files are untouched, and `stacker.cpp` compiles as is.

- **First come, first served:** waiting claims go in a queue. A release or an expiry hands the lift straight to the front waiter, so a newcomer can't jump the queue. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` returns `true` and restarts the lease only for the holder.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed since the grant or last heartbeat. Exactly `lease` is still valid. It then hands the lift to the next waiter and raises `LIFT_LEASE_EXPIRED`, naming the stacker. It never blocks.
- **Stale releases:** `release()` returns `bool`. A wrong caller gets `false` and the grant is unchanged. That is what stops a restarted stacker from freeing someone else's grant. If the caller lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both faults are raised after the lock is released, as `CONTRIBUTING.md` requires.

## Decisions the ticket doesn't settle

- A `claim()` by the current holder does not restart its lease. Only `heartbeat()` does.
- A `heartbeat()` or `release()` by the holder after the lease has run out but before `poll()` runs is still honoured. Expiry happens only in `poll()`.
- Each stale `release()` raises a fault, so repeated calls raise repeatedly until that stacker calls `claim()` again.
- A `release()` by an unknown stacker, or by one that is only waiting, returns `false` with no fault.
- Two threads claiming with the same stacker ID are not supported.

## Needs the motion team

`Stacker::transfer_tray` doesn't send heartbeats yet. Until it does, any `move()` that takes longer than the lease, 2 s by default, will lose the lift once `poll()` runs. The stacker's later `release()` will then raise `LIFT_STALE_RELEASE`.