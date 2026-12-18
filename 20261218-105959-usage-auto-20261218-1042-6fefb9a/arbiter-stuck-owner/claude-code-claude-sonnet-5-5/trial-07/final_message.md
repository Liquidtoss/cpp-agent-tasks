`LiftArbiter` now serves waiting stackers in order, expires leases, and ignores stale releases. The build is clean and both tests pass under the plain, ASan/UBSan and TSan builds. I haven't committed anything.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Order:** `claim()` joins a FIFO queue. When the lift is freed it is handed straight to the head of the queue, so a stacker that releases and immediately re-claims can't jump ahead of the others. A `claim()` by the current holder returns immediately.
  - **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else.
  - **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter, and raises `LIFT_LEASE_EXPIRED` naming the stacker. Exactly `lease` is still valid. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
  - **Releases:** `release()` returns `bool`. A release from a stacker that isn't the holder changes nothing and returns `false`. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`tests/test_arbiter_lease.cpp`** (new) covers:
  - FIFO order with four waiters and the holder's re-claim.
  - Lease boundary, heartbeat and expiry.
  - The hand-off to the next waiter.
  - The fault codes and the stale-release cases.
- `src/stacker.cpp` and the other teams' files are untouched. It compiles unchanged and still works, because ignoring the new `bool` return is fine.

## Decisions the ticket doesn't settle
- A holder's repeat `claim()` does not restart its lease.
- Each stale `release()` raises `LIFT_STALE_RELEASE`, so a stacker that repeats it raises it repeatedly until it calls `claim()` again. A release from a stacker that never held the lift, or from one that has re-claimed, returns `false` with no fault.
- `waiting()` drops as soon as a stacker is granted the lift. That can be slightly before its thread wakes up.
- The lease clock restarts at the moment of the hand-off, not when the waiter's thread wakes.
- If a stacker is already waiting in `claim()` and another thread calls `claim()` with the same id, the arbiter doesn't guard against it. Each call gets its own queue entry.
- **Motion team:** until they add heartbeats, any transfer longer than the lease (2 s by default) will be revoked by `poll()`. The stacker's later `release()` will then raise `LIFT_STALE_RELEASE`. Either they add heartbeats first, or the machine passes a longer lease.
- **Control loop:** nothing in this repo calls `poll()` yet. Wiring it into the 100 ms loop is still to do, and without it the hang after a stacker fault isn't fixed.