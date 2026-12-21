`LiftArbiter` now serves stackers in the order they called `claim()`, has leases with a `heartbeat()`, recovers from a faulted holder through `poll()`, and ignores releases from stackers that don't hold the lift. The code builds without warnings, and both the existing test and my new test pass in the normal, AddressSanitizer and ThreadSanitizer builds, each run 5 times. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_lease.cpp`. I didn't edit any file owned by another team, and `src/stacker.cpp` still compiles and works as it is. Nothing is committed.

## Changes

- **Queue (report 1):** each blocked `claim()` joins a queue. When the lift is released or a lease expires, it goes straight to the stacker at the front of the queue. A stacker that releases and immediately claims again can no longer jump ahead of the others; it goes to the back.
- **Leases (report 2):** the constructor takes `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery:** `poll()` never waits for the lift. When the holder has gone more than `lease` without a heartbeat (exactly `lease` is still fine), it takes the lift away, grants it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED`. The message names the stacker that lost the lift and says who got it, or that it's now free.
- **Stale releases (report 3):** `release()` returns `bool` and only takes effect if the caller holds the lift. If the caller lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both are raised only after the lock is released, as `CONTRIBUTING.md` requires. The test's fault log calls back into the arbiter to check this.
- **`waiting()`** returns the number of stackers still in the queue.
- **New tests** cover:
  - the queue order with five waiting stackers
  - a stacker that releases and claims again not getting ahead
  - a second `claim()` by the holder
  - the exact lease boundary and heartbeats
  - handing over after expiry, with the new holder's lease starting at its grant
  - stale and non-holder releases
  - calling `claim()` again clearing the stale state
  - four unchanged `Stacker`s running alongside a live `poll()` loop with no overlap and no faults

## Decisions the ticket doesn't settle

1. **A second `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` renews it.
2. **`LIFT_STALE_RELEASE` is raised on every stale `release()`,** not just the first, until that stacker calls `claim()` again. That follows the ticket's wording.
3. **Non-holder releases:** a release from a stacker that never held the lift, or that has claimed again since losing it, returns `false` without a fault.
4. **Grant then expiry:** if a waiting stacker is granted the lift and its lease runs out before its thread wakes, its `claim()` still returns. Its next `heartbeat()` or `release()` returns `false`.
5. **`waiting()` stops counting a stacker as soon as it is granted the lift,** even if its thread hasn't returned from `claim()` yet.
6. **Same id from two threads:** if two threads call `claim()` with the same id while another stacker holds the lift, they queue separately.
7. **A negative lease makes the constructor throw `std::invalid_argument`.** A zero lease is allowed.

## Something for the motion team

The fix for report 2 only works as long as nothing renews leases, which is the case now: a `Stacker` move that takes longer than 2 s will lose the lift while it's still moving. When that happens, the `release()` at the end of `transfer_tray` returns `false` and raises `LIFT_STALE_RELEASE`. Moves should stay under the lease until the motion team adds heartbeats.