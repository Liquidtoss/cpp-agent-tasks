I changed `LiftArbiter` to hand out the lift in FIFO order, with leases, heartbeats and recovery from a faulted holder. The build and both tests pass, including a ThreadSanitizer run. I didn't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Ordering:** `claim()` joins a FIFO queue. When the holder releases or loses the lift, the next waiter is granted it directly, so a stacker that releases and immediately re-claims can't jump the queue. If the same stacker claims again while already holding the lift, it returns at once and the grant is unchanged.
  - **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` returns true and restarts the lease only for the holder. A lease starts at the moment of grant, including a grant made inside `release()` or `poll()`.
  - **Recovery:** `poll()` never blocks. It takes the lift only when more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter.
  - **Stale releases:** `release()` returns `bool`. If the stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This closes the bug where a restarted line had a stale release free the lift under another stacker.
  - **Locking:** faults are raised after the mutex is dropped, as `CONTRIBUTING.md` requires.
  - **Counts:** `waiting()` counts only stackers still blocked in `claim()`. A waiter that has just been granted the lift is no longer counted.
- **`tests/test_arbiter_lease.cpp`:** new test using a fake clock. It covers FIFO order across four waiters, reclaim by the holder, the exactly-`lease` boundary, heartbeat, expiry handing the lift to a waiter, the lease starting at grant, and stale, stranger and double release.
- **Untouched:** `src/stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` and `test_arbiter_basic.cpp`.

## Decisions the ticket doesn't settle
1. **Stacker still using the lift after expiry.** `Stacker::transfer_tray` doesn't heartbeat, so any move longer than 2 s will lose the lift mid-motion. This stays true until the motion team adds heartbeats. They may need a longer `lease` in the meantime.
2. **Repeated stale releases.** A stacker that lost its lease and calls `release()` several times raises `LIFT_STALE_RELEASE` each time, until it calls `claim()` again.
3. **Releases by a stacker that never held the lift.** These return false and raise no fault. This covers a double release after a normal release, and a release by a stacker that never claimed.
4. **Claims by an already-queued stacker.** A second `claim()` for a stacker that is already waiting from another thread is queued as a separate waiter. I treated this as a caller error and didn't guard against it.
5. **Expiry with no waiter.** The lift becomes free.