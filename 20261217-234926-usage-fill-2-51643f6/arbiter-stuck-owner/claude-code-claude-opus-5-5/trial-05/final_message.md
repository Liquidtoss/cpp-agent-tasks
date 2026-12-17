I've reworked `LiftArbiter` to cover LIFT-214. The code builds cleanly, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I haven't committed anything.

**One thing to check before this ships:** `Stacker` doesn't send heartbeats yet. Until the motion team adds them, any tray move longer than the lease (2 s by default) will lose the lift partway through the move. That raises `LIFT_LEASE_EXPIRED`, and the stacker's later `release()` raises `LIFT_STALE_RELEASE`. Those moves should be timed, or the lease length agreed with the motion team.

## Changes
- **`include/lift/arbiter.hpp` / `src/arbiter.cpp`**
  - **First come, first served:** `claim()` now puts each waiting stacker in a queue. When the lift is released or its lease runs out, it goes directly to the first stacker in the queue, so a stacker that keeps coming back can't jump ahead. A `claim()` by the current holder returns immediately and keeps its grant and lease.
  - **Leases:** the constructor takes the new `lease` argument (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
  - **`poll()`:** if more than `lease` has passed, it takes the lift away, records the stacker as expired, grants the lift to the next waiting stacker and raises `LIFT_LEASE_EXPIRED`. The message names the stacker and how long it went without a heartbeat. `poll()` only holds the mutex briefly and never waits for the lift.
  - **`release()`** now returns `bool`. A release by a stacker that doesn't hold the lift returns `false` and changes nothing. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
  - Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new) covers:
  - first-come-first-served order with four waiting stackers, plus one coming back for another turn;
  - a repeat `claim()` by the holder, which doesn't restart the lease;
  - heartbeats, and the boundary (exactly `lease` is valid, `lease` + 1 ms expires);
  - the lift passing to the next stacker on expiry, and the new lease starting at the grant;
  - stale and unrelated releases;
  - a fault log that calls back into the arbiter, checking there's no deadlock;
  - four unchanged `Stacker`s running 800 transfers at the same time.

No files owned by other teams were edited, and `stacker.cpp` compiles unchanged. It ignores the new `bool`, which is why `release()` isn't marked `[[nodiscard]]`.

## Decisions the ticket doesn't settle
1. **`waiting()`** counts stackers still in the queue. A stacker drops out of the count when it's granted the lift, even if its thread hasn't woken up yet.
2. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does.
3. **A stacker stays "stale" until it calls `claim()` again,** so every release before that raises `LIFT_STALE_RELEASE`, not just the first. The same applies when the expired stacker is still waiting in the queue for a later grant.
4. **A stacker whose lease expires before its thread wakes** still returns from `claim()`, without holding the lift. This can only happen if the thread stays asleep for longer than the whole lease.
5. **The lease is measured from the time the lift is granted,** using `clock_.now()` inside whichever call makes the grant (`claim`, `release` or `poll`).
6. **All waiting stackers are woken together** at each hand-over, and each checks whether it was the one granted. That's simple and fine for a handful of stackers; a separate wake-up signal per stacker would scale better.
7. **Destroying the arbiter while stackers are blocked in `claim()`** isn't handled, same as before.