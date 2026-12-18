`LiftArbiter` now grants the lift first come, first served. It also has leases, a `poll()` recovery call and checked releases. The build and both tests pass, including the basic test, which I didn't edit. The thread-sanitizer build passes too. I didn't run the address-sanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Ordering:** `claim()` queues waiters by ticket and hands the lift to the front of the queue. A claim by the current holder returns immediately and keeps the grant.
  - **Lease and heartbeat:** the constructor takes a `lease` that defaults to 2 s, so existing callers still compile. `heartbeat(id)` restarts the lease and returns `true` only for the holder.
  - **`poll()`:**
    - **Expiry rule:** it revokes the lift only when more than `lease` has passed since the grant or the last heartbeat.
    - **Fault and handover:** it raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
  - **`release()`:**
    - **Normal release:** it returns `bool`. A release by the holder returns `true` and passes the lift to the next waiter.
    - **Stale release:** otherwise it returns `false` and leaves the grant unchanged. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift to expiry and hasn't called `claim()` since.
  - `waiting()` counts the queued claimers.
  - Faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp` (new):** covers first-come order, re-claim by the holder, the exact-lease boundary, heartbeat, expiry and handover, and stale and never-held releases. It drives time with a fake clock.
- **`src/stacker.cpp`:** untouched, and it still compiles. It ignores `release()`'s new return value and doesn't send heartbeats yet. A stacker holding the lift for more than 2 s will therefore lose it until the motion team adds heartbeats.

## Decisions the ticket doesn't settle
- **Repeat stale releases:** each stale `release()` raises `LIFT_STALE_RELEASE` again until that stacker calls `claim()`. I followed the ticket's wording literally.
- **Re-claim by the holder:** it doesn't restart the lease. Only `heartbeat()` does.
- **Lease on handover:** the next waiter's lease starts when it is granted the lift, not when it began waiting.
- **Idle lift:** a free lift never expires, and `poll()` does nothing when nobody holds it.
- **Never-held stackers:** a `release()` by a stacker that never held the lift returns `false` with no fault.