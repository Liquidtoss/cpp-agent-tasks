I've reworked `LiftArbiter` to serve waiting stackers in order, add leases with `heartbeat()` and `poll()`, and reject stale releases. It builds without warnings, and the existing test plus a new one pass in the normal, ThreadSanitizer and AddressSanitizer builds. I didn't touch any file owned by another team, and I haven't committed anything.

**Before you roll this out:** `Stacker::transfer_tray` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) will have the lift taken away partway through. Another stacker can then be on the lift while the first is still moving, and its later `release()` raises `LIFT_STALE_RELEASE`. Until the motion team adds heartbeats, either don't call `poll()` yet, or set the lease well above the longest move.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **Order:** each `claim()` takes a numbered ticket and joins a queue. `release()` and `poll()` hand the lift straight to the front of the queue, so a stacker that just released can't jump back in ahead of the others (the cause of report 1).
  - **Already holding:** a `claim()` by the current holder returns immediately.
  - **New API:** the constructor takes a lease length (default 2 s), and there are two new methods, `heartbeat()` and `poll()`.
    - The lease restarts at each grant and each heartbeat; exactly `lease` still counts as valid.
    - `poll()` only takes the internal lock briefly and never waits for the lift. When a lease runs out it raises `LIFT_LEASE_EXPIRED` and gives the lift to the next waiting stacker (report 2).
  - **`release()`** now returns `bool` and checks that the caller holds the lift (report 3, the old TODO).
  - **Faults:** always raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new) uses a fake clock and a fault log that calls back into the arbiter. It covers:
  - claim order with four waiters
  - a holder claiming again
  - `heartbeat()` results
  - expiry at exactly `lease` versus 1 ms over, and the hand-off after expiry
  - stale releases, and the stale state clearing after a new `claim()`
  - an unchanged `Stacker` workload with `poll()` running alongside

## Decisions the ticket doesn't settle
1. A `claim()` by the current holder doesn't restart its lease; only `heartbeat()` does.
2. A wrong `release()` raises no fault unless the stacker lost the lift through expiry. Each such stale release raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
3. If a stacker loses the lift while queued behind itself, it simply waits its turn again.
4. If the same stacker ID calls `claim()` from two threads at once, each call is queued separately. The second call isn't treated as the holder until it is granted.
5. Fault messages:
   - Expiry names the stacker, the lease length, and who got the lift next (or that it is free).
   - A stale release names the stacker and says the release was ignored.
6. `poll()` handles at most one expiry per call. The next holder starts a fresh lease when it is granted.

The `build/` directory from my test run is still there (the repo has no `.gitignore`).