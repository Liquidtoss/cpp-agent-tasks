All three field issues are fixed in `LiftArbiter`. It builds without warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 200 times under ThreadSanitizer with no failures. I only edited `include/lift/arbiter.hpp` and `src/arbiter.cpp`, plus one new test file. Nothing is committed.

## What changed

- **First come, first served:** each blocked `claim()` joins a queue in the order it started. When the holder releases, the lift goes straight to the stacker at the front of the queue. A stacker that releases and immediately claims again can't jump ahead of stackers already waiting. If the lift is free and nobody is waiting, `claim()` returns at once. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases:** the constructor takes a `lease` argument (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker and gives the lift to the next waiter. It only takes the internal lock briefly and never waits for the lift.
- **Stale releases:** `release()` now returns `bool`. A release by a stacker that doesn't hold the lift returns `false` and leaves the grant alone, which fixes report 3. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. The test checks this by reading the arbiter's state from inside `raise()`.
- `src/stacker.cpp` compiles unchanged and ignores the new return value of `release()`. I didn't mark `release()` `[[nodiscard]]`, because that would add warnings to the motion team's code.
- **New test** `tests/test_arbiter_lease.cpp` covers:
  - stackers getting the lift in the order they asked;
  - no queue-jumping;
  - a holder's repeat `claim()` not restarting the lease;
  - releases by a stacker that doesn't hold the lift;
  - the lease boundary, heartbeats and expiry hand-off;
  - stale-release faults, and that they stop after the stacker claims again;
  - other stackers still getting through after one faults while holding the lift.

## Decisions the ticket doesn't settle

1. **Stackers can lose the lift during long moves until heartbeats are added.** `Stacker::transfer_tray()` never sends a heartbeat. With the 2 s default, any move longer than 2 s will lose the lift partway through. The motion team should know this before deployment, or the line should pass a longer lease until their heartbeats land.
2. **Only `poll()` ends a lease.** If the lease has run out but `poll()` hasn't run yet, the holder still holds the lift, so `heartbeat()` and `release()` still succeed for it.
3. **A holder's repeat `claim()` doesn't restart the lease.** Only `heartbeat()` does, so a faulted stacker that resets and claims again can't keep the lift forever.
4. **`waiting()` drops as soon as the lift is handed on.** It counts stackers queued and not yet granted. The newly granted stacker isn't counted, even if its thread hasn't woken up yet.
5. **`LIFT_STALE_RELEASE` repeats.** It is raised on every release by an expired stacker until that stacker calls `claim()` again. A release by a stacker that never held the lift returns `false` without raising a fault.
6. **`poll()` gives the next waiter a fresh lease.** So one `poll()` call can expire at most one holder.
7. **Same stacker in two threads.** If two threads call `claim()` with the same ID while the lift is held by another stacker, both are queued separately. I treat that as misuse and haven't guarded against it.
8. **Zero or negative leases aren't checked.** A zero lease expires on the first `poll()` after any time has passed.