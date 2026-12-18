I changed `LiftArbiter` to cover all five points in the ticket. It builds, and both test executables pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **First come, first served.** Blocked `claim()` calls wait in a queue. Release and lease expiry hand the lift straight to the front of the queue, so a stacker can no longer be passed over. A `claim()` by the current holder returns immediately and doesn't restart its lease.
- **Leases.** The constructor takes the new `lease` argument, default 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder. A lease starts when the lift is granted. That includes a handoff to a waiter, even if the waiter hasn't woken up yet.
- **Recovery.** `poll()` never blocks. If the holder's lease is more than `lease` old, it hands the lift to the next waiter and then raises `LIFT_LEASE_EXPIRED` naming the stacker. Exactly `lease` is still valid. The fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases.** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is also raised. This fixes report 3: a late `release()` no longer frees the lift under another stacker.
- **Unchanged files.** `src/stacker.cpp` and the other teams' files are untouched. `Stacker` ignores the new `bool` from `release()`, and it never calls `heartbeat()`. A transfer longer than the lease will therefore expire until the motion team adds heartbeats.
- **Tests.** The new `tests/test_arbiter_lease.cpp` uses a manual clock. It covers FIFO order across four waiters, reentrant claim, the lease boundary, handoff on expiry, heartbeats, stale and unknown releases, and the fault codes and message.

**Decisions the ticket doesn't settle**
- A holder whose lease has run out but hasn't been polled yet still holds the lift. `heartbeat()` returns `true` and saves it, and only `poll()` takes the lift away.
- `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again, not just the first time.
- A `release()` by a stacker that never held the lift, or lost it some other way, returns `false` with no fault.
- A claim that finds the lift free and nobody queued takes it right away.
- A stacker that had the lift taken away stays "expired" until it calls `claim()`. That includes a `claim()` that is still waiting or that returns immediately because it holds the lift.
- A stacker that was granted the lift but expired before it woke up will still return from `claim()` believing it holds the lift. Its `release()` then returns `false`.
- `waiting()` stops counting a stacker as soon as the lift is granted to it, not when its thread wakes.

I left an untracked `build/` directory in the repo from my build.