`LiftArbiter` now serves waiting stackers first come, first served. It also has leases, `poll()` recovery and stale-release detection. The build is clean and both tests pass, including under ThreadSanitizer. The edits are in `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and the new tests are in `tests/test_arbiter_lease.cpp`.

**What changed**
- **FIFO:** `claim()` queues callers in arrival order. `release()` and lease expiry hand the lift straight to the front waiter, so nobody can jump the queue. A `claim()` by the current holder returns immediately and keeps its grant. `waiting()` is the queue length.
- **Leases:** the constructor takes the `lease` argument, defaulting to 2 s. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale release:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Compatibility:** `src/stacker.cpp` is untouched and compiles as before. It ignores the new return value, so it works without heartbeats.
- **Tests:** the new file covers FIFO order across threads and the lease boundary at exactly `lease` and `lease` + 1 ms. It also covers heartbeats, hand-off on expiry, the stale-release fault, and expiry with nobody waiting.

**Decisions the ticket doesn't settle**
- **Stackers without heartbeats:** `stacker.cpp` doesn't send heartbeats yet, so any transfer longer than the lease (2 s by default) will now be expired. The motion team needs to add heartbeats, or the line needs a longer lease until they do.
- **Late `claim()` from the holder:** a holder whose lease has run out but who `poll()` hasn't reached yet keeps its grant if it calls `claim()`. That call doesn't restart the lease, since only `heartbeat()` does.
- **A `heartbeat()` or `claim()` that beats `poll()`:** a late `heartbeat()` also succeeds if it arrives before `poll()` runs. That means expiry is only enforced at `poll()` time.
- **Repeated stale releases:** the "lost the lift and hasn't claimed since" state lasts until that stacker calls `claim()` again. Each repeated stale `release()` therefore raises another `LIFT_STALE_RELEASE`.
- **Releases from unknown stackers:** a `release()` from a stacker that never held the lift, or one that has claimed again since expiry, returns `false` silently.
- **Queued stacker that lost the lift:** the stacker that lost the lift can queue again with `claim()`. That clears its stale state, so a later stale `release()` from it raises no fault.
- **Duplicate claims:** two threads claiming with the same ID are queued separately. The ticket doesn't define this case.

I left the `build/` directory in place. It's untracked, so you may want to delete it or add it to `.gitignore`.