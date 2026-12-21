`LiftArbiter` now serves stackers first come, first served, and it has leases, `heartbeat()` and `poll()`. A stale `release()` can no longer take the lift from another stacker. The build is clean and all tests pass, including a ThreadSanitizer run. I didn't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`**:
  - **Ordering:** `claim()` takes a ticket and joins a FIFO queue. The lift is handed straight to the head of the queue, so a waiter can't be overtaken. A `claim()` by the current holder returns immediately and keeps its grant.
  - **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
  - **Recovery:** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` is still valid. It grants the lift to the next waiter, then raises `LIFT_LEASE_EXPIRED` naming the stacker. It never blocks, and it raises the fault outside the lock.
  - **Release:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`tests/test_arbiter_lease.cpp`** is new. It covers FIFO order, re-claim by the holder, the lease boundary, heartbeat, expiry and handoff, and the stale-release fault.
- I didn't touch `src/stacker.cpp` or any other file owned by another team. `Stacker` compiles and works unchanged. It never sends heartbeats, so a move that takes longer than the lease would lose the lift until the motion team adds them.

## Decisions the ticket doesn't settle
- A re-`claim()` by the holder does not renew its lease. Only `heartbeat()` does.
- `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again, not just the first one.
- `waiting()` counts only stackers still queued. A waiter that has been granted the lift but hasn't woken up yet already shows as the holder.
- A grant's lease starts at the moment of the handoff, not when the waiter's thread wakes up.
- The lease length isn't validated. A zero lease expires the holder on the next `poll()` after any time passes.
- If a stacker claims again while it still holds the lift and then releases, that's a single release. Claims don't nest.
- `build/` is left as untracked build output.