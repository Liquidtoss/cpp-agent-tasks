`LiftArbiter` now serves claims in order, expires leases and rejects stale releases. The build is clean, and both test executables pass in the normal build and under ThreadSanitizer. I didn't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Ordering:** blocked claims go into a FIFO queue. When the lift is released or expires, it passes straight to the front waiter, so nobody can jump the queue. A `claim()` by the current holder returns immediately.
  - **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder. A lease starts when the lift is granted.
  - **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift, grants it to the next waiter and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. Exactly `lease` is still valid.
  - **Releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is also raised.
  - **Faults:** `FaultLog::raise()` is always called after the lock is dropped, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`:** a new file that covers:
  - FIFO order across four waiters
  - a repeated `claim()` by the holder
  - the exact-`lease` boundary
  - heartbeats
  - expiry hand-off
  - the stale-release fault
  - the lease starting at grant
  - the stale marker clearing after a new `claim()`
- I didn't touch `src/stacker.cpp` or the other files owned by other teams. It compiles unchanged and ignores the new `bool` return.

## Decisions the ticket didn't settle
- **Re-claim by the holder** doesn't restart its lease. Only `heartbeat()` does.
- **Stale marker:** it stays until the stacker's next `claim()`. Every stale `release()` before then raises `LIFT_STALE_RELEASE` again, not just the first.
- **Never-held releases:** a `release()` from a stacker that never held the lift, or that lost it some other way, returns `false` with no fault.
- **`waiting()` after a hand-off:** a waiter that has been granted the lift stops counting as waiting immediately, even if its thread hasn't woken yet.
- **Stackers that don't heartbeat:** until the motion team adds `heartbeat()` calls, any transfer that runs longer than 2 s will lose the lift to `poll()` and raise a fault.