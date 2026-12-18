`LiftArbiter` now serves stackers first come, first served, has leases and recovery, and ignores stale releases. The build is clean and both tests pass, including under ThreadSanitizer. I did not run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **FIFO:** `claim()` joins a ticket queue and is handed the lift directly, so `holder()` changes as soon as the lift is handed over. A `claim()` by the current holder returns immediately and keeps its grant. `waiting()` is the queue length.
  - **Leases:** The constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. A lease starts at the grant, including a handoff to a waiter.
  - **`poll()`:** If more than `lease` has passed, it revokes the lift, raises `LIFT_LEASE_EXPIRED` naming the stacker, and grants the lift to the next waiter. It never blocks, and a lease of exactly `lease` is still valid. The fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
  - **`release()`:** It returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`tests/test_arbiter_lease.cpp` (new):** It uses a fake clock and covers FIFO order, re-claim, lease boundaries, heartbeat, expiry handoff, and stale releases.
- I didn't touch `src/stacker.cpp`, `include/lift/stacker.hpp` or `tests/test_arbiter_basic.cpp`, and the existing test passes unchanged.

## Decisions the ticket doesn't settle
- **Stacker lease conflict:** `Stacker::transfer_tray` doesn't send heartbeats yet, so any `move()` longer than the lease (2 s by default) will have the lift revoked by `poll()`. The motion team needs to add heartbeats, or the machine should construct the arbiter with a longer lease until they do.
- **Stale-release alarm:** It fires once per expiry. The "lost the lift" mark is cleared after the first stale `release()` or by a new `claim()`, so repeated releases don't flood the console. A release by a stacker that never held the lift returns `false` with no fault.
- **Re-claim and lease:** A holder's `claim()` doesn't restart its lease. Only `heartbeat()` does.
- **Expired holder that still calls `claim()`:** If `poll()` hasn't run yet, it returns immediately. If `poll()` has revoked the lift, it queues like any other stacker.
- **Duplicate claims:** If the same id is already waiting and calls `claim()` again, it gets a second queue entry. This is unchanged from before, and I treated it as a misuse that needs no special handling.