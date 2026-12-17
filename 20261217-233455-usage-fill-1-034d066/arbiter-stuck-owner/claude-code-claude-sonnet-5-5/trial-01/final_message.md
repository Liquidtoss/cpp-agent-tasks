`LiftArbiter` now serves waiting stackers in the order their `claim()` calls started, and it takes the lift back from a holder whose lease has run out. The build is clean and both test executables pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Order:** a ticketed FIFO queue replaces the old wait-for-free loop. The lift is handed straight to the front waiter on `release()` or lease expiry, so a stacker can't jump the queue between the release and the waiter waking. `claim()` by the current holder returns at once.
  - **Constructor:** `LiftArbiter(clock, faults, lease = 2s)`.
  - **`heartbeat(id)`:** returns true and restarts the lease only for the holder. The lease starts when the lift is granted.
  - **`poll()`:** takes the lift if more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with a message that names the stacker, then grants the lift to the next waiter. It never blocks.
  - **`release()`:** returns `bool`. A non-holder gets `false` and the grant is unchanged. A stacker that lost the lift to expiry and hasn't called `claim()` since also raises `LIFT_STALE_RELEASE`.
  - **Locking:** faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires.
  - **`waiting()`:** counts only stackers still queued, not ones already granted the lift but not yet woken.
- **`tests/test_arbiter_lease.cpp` (new):** covers FIFO order across four waiters, re-claim by the holder, the exact-`lease` boundary, heartbeat, handoff on expiry, the fault text, stale and stranger releases, and a new holder's lease starting at its grant.
- **Not touched:** `src/stacker.cpp` and the other files owned by other teams. `stacker.cpp` compiles unchanged and ignores the new `bool` from `release()`.

## Decisions the ticket doesn't settle
- **Re-claim and the lease:** a re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- **Repeated stale releases:** each stale `release()` raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. I read "hasn't called `claim()` since" literally.
- **Expired stacker waiting again:** if a stacker that lost the lift calls `claim()` and queues, its stale marker is cleared. A `release()` from it while it waits returns `false` with no fault.
- **Release by a stacker that never held the lift:** it returns `false` and raises nothing.
- **Fault message text:** `LIFT_LEASE_EXPIRED` reads "stacker N lost the lift: lease expired without heartbeat". `LIFT_STALE_RELEASE` reads "stacker N released the lift after its lease expired".
- **Stackers that don't heartbeat yet:** until the motion team adds heartbeats, any transfer longer than 2 s will lose the lift once `poll()` is running. They need to know this before `poll()` is wired into the 100 ms loop.
- **Expiry timing:** expiry is only checked when `poll()` runs, so a lease can overrun by up to one poll period (about 100 ms).