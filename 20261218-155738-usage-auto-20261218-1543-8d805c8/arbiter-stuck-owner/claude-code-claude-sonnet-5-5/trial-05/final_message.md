`LiftArbiter` now has first-come-first-served claims, leases, expiry recovery and stale-release detection. It builds, and the existing test plus the new `tests/test_arbiter_lease.cpp` pass. I ran them normally and under ThreadSanitizer. I didn't run the AddressSanitizer build. I left `stacker.cpp` and the other teams' files alone, and it compiles unchanged.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **Ordering:** blocked `claim()` calls wait in a FIFO queue, and the lift is handed over directly to the front waiter. That ends the starvation, because a stacker that just released can no longer grab the lift ahead of one that has been waiting. A `claim()` by the current holder returns immediately and keeps its grant. `waiting()` is the queue length.
- **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` if `id` holds the lift, otherwise `false`. The lease starts at grant.
- **Recovery:** `poll()` takes the lift if more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Stale release:** `release()` returns `bool`. If `id` lost the lift to expiry and hasn't called `claim()` since, a failed release also raises `LIFT_STALE_RELEASE`. Both fault types are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
- **Tests:** the new file covers FIFO order across four threads, reentrant claim, lease boundary, heartbeat, expiry hand-off, and stale and stranger releases.

**Decisions the ticket doesn't settle**
- A repeat `claim()` by the holder doesn't restart its lease. Only `heartbeat()` does.
- Because `stacker.cpp` doesn't send heartbeats yet, a stacker whose `move()` runs longer than the lease (2 s by default) will lose the lift once `poll()` runs. Its later `release()` then raises `LIFT_STALE_RELEASE`. The motion team needs to add heartbeats, or a longer lease needs to be configured.
- The stale-release marker for a stacker is cleared only when that stacker calls `claim()`. Repeated stale releases keep raising the fault until then.
- A `release()` by a stacker that never held the lift, and wasn't expired, returns `false` without a fault.
- If the same id has two concurrent `claim()` calls, each gets its own queue slot.
- When the lift is granted by `poll()` or `release()`, the new holder's lease starts at that moment, not when its thread wakes.