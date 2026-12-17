I changed `LiftArbiter` to cover all five requirements. It builds, and the existing basic test and a new test file (`tests/test_arbiter_lease.cpp`) pass. Both also pass under ThreadSanitizer. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp`, `stacker.hpp` or the other owned files. `build/` is untracked, so you may want to delete it or add it to `.gitignore`.

## What changed

- **First come, first served:** blocked `claim()` calls now wait in a queue and are served in the order their calls started. A `claim()` by the current holder returns immediately and keeps its grant.
- **Handoff:** whoever frees the lift (`release()` or `poll()`) gives it directly to the next waiter, so a new arrival can't jump the queue.
- **Leases:** the constructor takes a lease length (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. A lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with the stacker's id in the message, grants the lift to the next waiter, and never blocks. `raise()` is called after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A call by a non-holder changes nothing and returns `false`. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Tests:** the new file uses a fake clock and covers FIFO order, re-claim by the holder, the lease boundary, heartbeat, expiry handing over to a waiter, and stale and normal releases.

## Decisions the ticket doesn't settle

- **Re-claim by the holder:** it does not restart the lease. Only `heartbeat()` does.
- **Repeated stale releases:** `LIFT_STALE_RELEASE` is raised on every stale release until that stacker calls `claim()` again, not just the first. This follows the ticket's wording literally.
- **`claim()` clears stale state:** a `claim()` call, even one still queued, clears the stacker's "expired" mark.
- **Lease timing at expiry:** a `heartbeat()` that arrives after the lease ran out but before `poll()` runs still succeeds. Expiry only happens inside `poll()`.
- **Handoff and the lease clock:** the next waiter's lease starts when `poll()` or `release()` hands it the lift. The grant time is read from the clock at that moment, not when the waiter's thread wakes up.
- **`waiting()` after a grant:** a stacker stops counting as waiting when the lift is granted to it, even if its thread hasn't woken yet.
- **Motion team's `Stacker::transfer_tray`:** it doesn't send heartbeats yet. Until the motion team adds them, any move that runs longer than the lease (2 s by default) will lose the lift when `poll()` runs. Its `release()` will then return `false` and raise `LIFT_STALE_RELEASE`.