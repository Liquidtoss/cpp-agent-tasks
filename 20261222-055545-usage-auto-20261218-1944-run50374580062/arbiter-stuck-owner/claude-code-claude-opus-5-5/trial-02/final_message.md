I've changed `LiftArbiter` to fix all three field reports. The code builds with no warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I only edited `include/lift/arbiter.hpp` and `src/arbiter.cpp`, plus one new test file; nothing owned by another team was touched, and `src/stacker.cpp` compiles unchanged. Nothing is committed yet.

## Changes
- **First come, first served:** each `claim()` takes a numbered place in a queue. When the lift is freed it goes straight to the stacker at the front, so a newcomer can't jump the queue. A `claim()` by the stacker that already holds the lift returns at once. `waiting()` is the length of that queue.
- **Leases:** the constructor takes a `lease` length (default 2 s). Every grant starts a lease, and `heartbeat(id)` restarts it.
- **Recovery:** `poll()` only holds the internal lock briefly and never waits for the lift. Once more than `lease` has passed, it takes the lift away, hands it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED`. The message names the stacker that lost the lift and, if there is one, the stacker that got it.
- **Stale releases:** `release()` returns `bool` and only frees the lift if the caller holds it. The arbiter remembers which stackers lost the lift through expiry; a `release()` from one of them raises `LIFT_STALE_RELEASE` until it calls `claim()` again. Faults are always raised after the lock is let go, and a test checks this by having the fault log read the arbiter's state from inside `raise()`.
- **Tests:** `tests/test_arbiter_lease.cpp` covers:
  - claim order
  - a repeat `claim()` by the holder
  - `release()` and `heartbeat()` from a stacker that doesn't hold the lift
  - the exact lease boundary, and that a heartbeat restarts the lease
  - a lease expiring and the lift passing to the next stacker
  - stale releases before and after a new `claim()`
  - mutual exclusion with 4 `Stacker`s doing 800 transfers

## Decisions the ticket doesn't settle
1. **Deploying before the motion team adds heartbeats is risky.** `Stacker` never calls `heartbeat()`, so any `transfer_tray` whose move takes more than 2 s will have the lift taken away mid-move and handed to another stacker. The motion team needs heartbeats in place first, or the lease should be set well above the longest move in the meantime.
2. **Only `poll()` takes the lift away.** Between the lease running out and the next `poll()` (up to 100 ms), the holder still holds the lift: `heartbeat()` returns `true` and `release()` works normally.
3. **A repeat `claim()` by the holder doesn't restart the lease and isn't counted.** One `release()` frees the lift no matter how many times the holder claimed it.
4. **The same stacker can wait in `claim()` twice.** If two calls with the same id are blocked at once (for example a stacker that reset while waiting), each takes its own place in the queue.
5. **When the "lost the lift" mark is cleared.** A stacker loses it when it calls `claim()`, and also when it is granted the lift from a `claim()` that was already waiting.
6. **Stale-release faults repeat.** Each stale `release()` raises its own `LIFT_STALE_RELEASE` until the stacker calls `claim()` again.
7. **One expiry per `poll()`.** If the next stacker's lease has also run out, it is only taken away on a later `poll()`. In practice this can't happen because every grant starts a fresh lease.
8. **I added a header comment and made the class non-copyable.** The comment describes the queue order and leases; the class holds a mutex, so copying it never made sense.

The `build/` directory from the build is still in the working tree and untracked; there's no `.gitignore` for it.