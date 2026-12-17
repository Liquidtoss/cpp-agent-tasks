I've made all five changes to `LiftArbiter`. The build is clean, and both test executables pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp`, `stacker.hpp` or any other file owned by another team. The new `release()` return value is simply ignored there.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **First come, first served.** `claim()` now queues waiters by ticket and hands the lift over directly to the next in line. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases.** The constructor takes a lease length that defaults to 2 s. `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. A lease starts when the lift is granted.
- **Recovery.** `poll()` never blocks. If more than the lease has passed (exactly the lease is still valid), it takes the lift away. It then grants the lift to the next waiter and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. The fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases.** `release()` returns `bool`. A non-holder's release leaves the grant unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`waiting()`.** It now counts the stackers still queued in `claim()`.

**Tests.** I added `tests/test_arbiter_lease.cpp`, which uses a fake clock and fault log. It covers:
- first-come-first-served order
- re-claim by the holder
- the exact-lease boundary
- heartbeat
- expiry handing the lift to a waiter
- both fault codes
- the stale marker clearing on `claim()`
- `poll()` with no holder or no waiters

**Decisions the ticket doesn't settle**
- A re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again, not just the first time.
- Releasing a lift you never held, with no prior expiry, returns `false` silently.
- If a lease expires and nobody is waiting, the lift becomes free.
- The new holder's lease starts when the lift is handed to it, not when its `claim()` began.
- `waiting()` drops as soon as a waiter is granted the lift, even if its thread hasn't woken yet.
- Nothing calls `heartbeat()` yet, because the motion team adds that. Until then, any stacker that holds the lift longer than 2 s will lose it at the next `poll()`.
- If the same id has two threads in `claim()` at once, that isn't specially handled.

I left the `build/` directory in the working tree. It's untracked, so delete it if you don't want it.