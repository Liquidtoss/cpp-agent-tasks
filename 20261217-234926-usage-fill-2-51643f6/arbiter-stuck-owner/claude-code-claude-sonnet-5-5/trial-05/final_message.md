`LiftArbiter` now has first-come-first-served claims, leases, `poll()` recovery and stale-release detection. The build and both tests pass, and `test_arbiter_lease` also passes under ThreadSanitizer.

## What changed
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - **Constructor:** it now takes `lease`, defaulting to 2 s.
  - **Ordering:** waiters sit in a FIFO queue, and a freed lift is handed straight to the front waiter. A newcomer can't jump the queue while a woken thread is still getting scheduled, which is what let one stacker starve before.
  - **`claim()`:** a claim by the current holder returns immediately and keeps its grant.
  - **`heartbeat(id)`:** it restarts the lease and returns `true` only for the holder.
  - **`poll()`:** it never blocks. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, grants it to the next waiter, and raises `LIFT_LEASE_EXPIRED` naming the stacker.
  - **`release()`:** it returns `bool`. A non-holder gets `false` and the grant is untouched. If that stacker lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
  - **Faults:** `raise()` is always called after the lock is dropped, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new): FIFO order across four waiters, re-claim by the holder, the exact-lease boundary, heartbeat, expiry handoff, both fault codes, and the stale state clearing on `claim()`.
- **Not touched:** `stacker.cpp`, `stacker.hpp` and `test_arbiter_basic.cpp` are unchanged and still compile and pass. Until the motion team adds heartbeats, any `move()` longer than the lease will be expired by `poll()`.

## Decisions the ticket doesn't settle
- **`waiting()` and handoff:** a waiter is removed from the count when the lift is granted to it, not when its thread wakes. `holder()` and `waiting()` therefore always agree.
- **Re-claim and the lease:** a re-claim by the holder does not restart its lease. Only `heartbeat()` does.
- **Late heartbeat:** `heartbeat()` doesn't check expiry itself. A heartbeat that arrives after the lease has run out but before `poll()` runs still saves the lift. Only `poll()` takes it away.
- **Stale flag:** it stays set until that stacker calls `claim()`, so repeated stale releases raise repeated faults. Releases by stackers that never held the lift return `false` with no fault.
- **Expired stacker still waiting:** if a stacker whose lease expired is still inside its original `claim()` call, nothing happens to it. It is already holding the lift in its own mind and will simply see `release()` return `false`.
- **Same id waiting twice:** each blocked `claim()` call is queued separately. The ticket stops them from being mixed up, but a stacker that claims from two threads at once isn't a supported pattern.