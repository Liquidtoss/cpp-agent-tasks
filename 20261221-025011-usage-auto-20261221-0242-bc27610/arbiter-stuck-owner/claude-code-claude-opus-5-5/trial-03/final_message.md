I've changed `LiftArbiter` to meet the ticket. The project builds with no warnings, and both the existing test and my new one pass in the normal build and in the AddressSanitizer and ThreadSanitizer builds. Nothing is committed.

**One thing to deal with before this goes on the line:** `src/stacker.cpp` doesn't send heartbeats yet. So any `transfer_tray()` whose move runs longer than the 2 s lease will lose the lift partway through. `poll()` will then give the lift to the next stacker while the first one's tray may still be on it. After that the first stacker's `release()` returns `false` and raises `LIFT_STALE_RELEASE`. `Stacker` ignores the return value, so it carries on, but the two stackers could physically collide. The motion team's heartbeats need to ship at the same time as this change, or the lease needs to be set longer than the longest move until they do.

## What changed
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **First come, first served:** each `claim()` takes a ticket and joins a queue. `release()` and `poll()` hand the lift straight to the stacker at the front, so a stacker that releases and immediately claims again can't jump ahead of stackers already waiting. A `claim()` by the current holder returns at once.
  - **Leases:** the new constructor argument sets the lease length (default 2 s). The lease starts at the grant, including grants handed on by `release()` or `poll()`, and `heartbeat()` restarts it.
  - **`poll()`:** it only takes the lock briefly and never waits. It expires the holder only when strictly more than `lease` has passed, then hands the lift on and raises `LIFT_LEASE_EXPIRED`. The message gives the stacker id and how long it went without a heartbeat.
  - **`release()`:** it now returns `bool`. Stackers that lost the lift through expiry are tracked until their next `claim()`, and a `release()` from one of them raises `LIFT_STALE_RELEASE`.
  - **Faults:** both are raised after the lock is released, as `CONTRIBUTING.md` requires.
  - **`waiting()`:** it returns the length of the queue.
- **`tests/test_arbiter_lease.cpp` (new):** uses a fake clock and a fault log that calls back into the arbiter from `raise()`, so the test would deadlock if a fault were raised while the lock is held. It covers:
  - claims served in order, and no jumping the queue
  - a repeat `claim()` by the holder
  - heartbeats, including from non-holders
  - the exact-lease boundary
  - expiry handing the lift to the next waiter (field report 2)
  - stale releases (field report 3)
  - a contention test using the unchanged `Stacker`

I didn't edit any file owned by another team.

## Decisions the ticket doesn't settle
1. **A late holder can still renew.** If the lease has run out but `poll()` hasn't run yet, the stacker still holds the lift, so `heartbeat()` and `release()` succeed. Only `poll()` enforces expiry.
2. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does that, and one `release()` frees the lift no matter how many times the holder claimed it.
3. **When a stacker stops counting as stale:** its next `claim()` clears it. Until then, every `release()` from it raises `LIFT_STALE_RELEASE` again, not just the first.
4. **A wrong release that isn't stale is silent.** If a stacker that never held the lift (or is only waiting for it) calls `release()`, it returns `false` and raises no fault.
5. **Two simultaneous claims with the same id** (from two threads) get separate places in the queue. I assumed each stacker has one control thread and didn't guard against this.
6. **Fault message wording** is my own; the ticket only requires it to name the stacker.