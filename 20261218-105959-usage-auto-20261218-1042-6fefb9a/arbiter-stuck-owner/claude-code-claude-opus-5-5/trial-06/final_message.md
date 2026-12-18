I've changed `LiftArbiter` to do everything the ticket asks. It builds with no warnings. The existing test and a new test file pass in the normal build and under AddressSanitizer and ThreadSanitizer, and both also passed 20–30 repeated runs. I only touched `include/lift/arbiter.hpp` and `src/arbiter.cpp`, plus the new test file. `stacker.cpp` and the other files owned by other teams are unchanged, and `Stacker` still builds and works against the new API.

## Changes

- **First come, first served:** stackers waiting in `claim()` form a queue. When the lift is released or a lease expires, the arbiter gives it straight to the first stacker in the queue, so a stacker that keeps claiming can no longer jump ahead of one that is already waiting (report 1). A stacker that is idle when the lift is free and nobody is queued gets it immediately. A `claim()` by the current holder returns at once.
- **Leases:** the constructor now takes a `lease` argument (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery with `poll()`:** if more than `lease` has passed (exactly `lease` is still valid), `poll()` takes the lift away, raises `LIFT_LEASE_EXPIRED` with a message like "stacker 3 lease on the lift expired…", and gives the lift to the next waiting stacker. It only briefly locks the arbiter's internal mutex and never waits for the lift. This fixes report 2.
- **Stale releases:** `release()` returns `bool`, and a release by any stacker that doesn't hold the lift changes nothing (report 3). If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both faults are raised after the lock is released. A test checks this with a fault log that calls `holder()` from inside `raise()`.
- **New tests** in `tests/test_arbiter_lease.cpp` use a manual clock. They cover:
  - claim order with four waiters, and a holder claiming again
  - direct handover, so a stacker can't jump ahead of one already waiting
  - a release by a stacker that never held the lift
  - heartbeats, including the exact-lease boundary
  - the 2 s default lease
  - expiry handing the lift to the next waiter, who gets a fresh lease
  - stale release, and the stale fault no longer firing once that stacker claims again
  - four `Stacker`s under contention with a polling thread, checking that only one uses the lift at a time

## Decisions the ticket doesn't settle

1. **The motion team needs to add heartbeats before this goes live.** `stacker.cpp` doesn't send heartbeats yet, so any tray move longer than the lease (2 s by default) will lose the lift mid-move. That raises `LIFT_LEASE_EXPIRED`, and the stacker's later `release()` raises `LIFT_STALE_RELEASE`. Until heartbeats are in, you could pass a longer lease.
2. **A holder claiming again doesn't restart its lease.** "Keeps its grant" seemed to mean the existing grant, and its lease, stay as they are; only `heartbeat()` restarts the lease.
3. **Lease expiry while a waiter is still waking up.** If the lift is handed to a waiting stacker and its lease runs out before its `claim()` returns, `claim()` doesn't return as if it held the lift. That stacker goes back to the end of the queue. Without this, two stackers could use the lift at once. It's still treated as an expiry: the fault is raised and the stacker is marked stale.
4. **How long the stale-release fault applies.** A stacker stays marked stale until it calls `claim()` again, so repeated stale releases each raise the fault. Calling `claim()` clears the mark even if that claim is still waiting.
5. **Non-holder release that isn't stale.** A release by a stacker that doesn't hold the lift and never lost it through expiry returns `false` and raises nothing.
6. **What `waiting()` counts.** As before, it counts stackers that are blocked in `claim()`, including one that has just been handed the lift but whose `claim()` hasn't returned yet.
7. **Several threads using the same stacker ID.** Each `claim()` call gets its own place in the queue.

I haven't committed anything; the changes are in the working tree on `master`.