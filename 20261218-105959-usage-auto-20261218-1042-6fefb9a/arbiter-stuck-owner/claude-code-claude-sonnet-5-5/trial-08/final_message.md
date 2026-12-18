`LiftArbiter` now has first-come-first-served claims, leases, expiry recovery and stale-release detection. It builds, and the existing basic test plus a new `tests/test_arbiter_lease.cpp` pass. The new tests also pass under ThreadSanitizer. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp` or any other file owned by another team.

## Changes
- **Order.** Blocked stackers sit in a FIFO queue and each is handed the lift directly, so a newly arriving `claim()` can't jump ahead of them. A `claim()` by the current holder returns immediately and keeps the existing grant and lease.
- **Constructor.** It now takes `lease`, defaulting to 2 s. Existing two-argument callers still compile.
- **`heartbeat(id)`.** Restarts the lease and returns `true` if `id` holds the lift, otherwise `false`.
- **`poll()`.** It expires a lease only when more than `lease` has passed since the grant or last heartbeat; exactly `lease` is still valid. On expiry it takes the lift away, grants it to the next waiter, and raises `LIFT_LEASE_EXPIRED` naming the stacker. It never blocks. Fault calls are made after the lock is released, as `CONTRIBUTING.md` requires.
- **`release(id)`.** Returns `bool`. A valid release passes the lift to the next waiter. An invalid one changes nothing, and raises `LIFT_STALE_RELEASE` if `id` lost the lift to expiry and hasn't called `claim()` since.
- **Tests.** The new file covers FIFO order, re-claim, the lease boundary, heartbeat, expiry handing the lift to a waiter, stale release, and a new `claim()` clearing the stale flag.

## Decisions the ticket doesn't settle
- **Existing stacker code will lose the lift on long moves.** `Stacker::transfer_tray` doesn't send heartbeats yet. Any `move()` that runs longer than the lease (2 s by default), while `poll()` is running, will cost the stacker the lift. Its `release()` then returns `false` and raises `LIFT_STALE_RELEASE`. The motion team should add heartbeats before `poll()` goes into the control loop.
- **Stale flag lifetime.** Each stale `release()` raises a fault, not just the first, until that stacker calls `claim()` again.
- **Lease expiry with no waiters.** The lift is simply freed.
- **Waiter count timing.** `waiting()` drops as soon as a waiter is granted the lift, which can be slightly before its thread wakes.
- **Same id in two claims.** Two threads claiming with the same id queue as two separate waiters, and nothing prevents this.
- **Leftover build directory.** `build/` is untracked and has no `.gitignore` entry, so you may want to delete it.