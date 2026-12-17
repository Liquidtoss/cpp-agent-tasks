I've rewritten `LiftArbiter` so stackers get the lift in order, leases expire, and stale releases are caught. It builds without warnings, and both the existing test and a new test pass in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 30 more times under ThreadSanitizer with no failures. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. None of the files `CONTRIBUTING.md` assigns to other teams were touched.

**Changes**
- **First come, first served:** stackers waiting in `claim()` form a queue. When the lift is released or a lease expires, it goes straight to the first stacker in the queue, so no other stacker can take it in between. A `claim()` from the current holder returns immediately and keeps its grant. A new stacker only takes a free lift directly if nobody is waiting.
- **Leases:** the constructor now takes a lease length, defaulting to 2 s, so existing callers still compile. A lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` with the message "stacker N did not renew its lift lease; lift taken away" and hands the lift to the next waiting stacker. It only takes the internal lock briefly and never waits for the lift.
- **Stale releases:** `release()` returns `bool`. A release by anyone other than the holder returns `false` and leaves the grant alone; this fixes report 3. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both faults are raised after the lock is released. The new test checks this with a fault log that calls `holder()` from inside `raise()`.
- **New test** (`tests/test_arbiter_lease.cpp`) uses a fake clock and covers:
  - claim order and a holder claiming again;
  - heartbeats, and the exact-`lease` boundary;
  - expiry handing the lift to the next stacker, and the new holder's lease starting at its grant;
  - stale and non-stale wrong releases;
  - `poll()` not blocking;
  - four real `Stacker`s running concurrently.

**Decisions the ticket doesn't settle**
1. **Expiry only happens in `poll()`.** A holder that is past its lease but hasn't been polled yet still counts as the holder: `heartbeat()` keeps its lease alive and `release()` works normally. This is safe, because nobody else gets the lift until `poll()` runs.
2. **A holder calling `claim()` again doesn't restart the lease.** Only a grant or a heartbeat does.
3. **`waiting()`** counts stackers that are queued and not yet granted. A stacker that has just been granted but hasn't woken up yet counts as the holder, not as waiting.
4. **Stale-release faults repeat.** A stacker whose lease expired gets `LIFT_STALE_RELEASE` on every `release()` until it calls `claim()` again. Starting a `claim()` clears that state, even while the stacker is still queued.
5. **Bad leases are rejected.** A negative lease makes the constructor throw `std::invalid_argument`. A lease of zero is allowed.
6. **Same stacker in two threads:** if one stacker ID calls `claim()` from two threads while the lift is held by someone else, it is queued twice and served twice.

**Before deploying:** `Stacker::transfer_tray` doesn't send heartbeats yet. Until the motion team adds them, any tray move that takes longer than the lease will lose the lift partway through. That stacker's `release()` then returns `false`, which `Stacker` ignores, and the operator sees `LIFT_LEASE_EXPIRED` and `LIFT_STALE_RELEASE`. Until heartbeats are in, the line should be built with a lease longer than the slowest move.