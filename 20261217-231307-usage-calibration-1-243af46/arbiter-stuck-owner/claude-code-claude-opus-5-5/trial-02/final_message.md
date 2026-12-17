I've rewritten `LiftArbiter` to fix all three field reports. The build has no warnings, and both the existing test and my new one pass in the plain, AddressSanitizer and ThreadSanitizer builds. I didn't touch any file another team owns, and I haven't committed anything.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** blocked `claim()` calls now wait in a queue in the order they started. A release or expiry hands the lift straight to the first stacker in line, so a stacker that releases and claims again can't jump ahead of the others. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes a `lease` length, defaulting to 2 s. The lease starts when the lift is granted, including when it's handed over by a release or by `poll()`. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery (report 2):** `poll()` takes the lift away only once *more* than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker (e.g. "stacker 1 held the lift past its 2000 ms lease; lift taken away") and grants the lift to the next waiting stacker. It only takes the mutex briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` returns `bool`. When a stacker that isn't the holder calls it, it returns `false` and the grant stays as it is. Previously it simply cleared the holder. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Both faults are raised after the lock is released, as `CONTRIBUTING.md` requires. A test has `raise()` call back into the arbiter to check this doesn't deadlock.
- I made the class non-copyable, since it holds a mutex.

**`tests/test_arbiter_lease.cpp` (new):** uses a manual clock. It covers:
- FIFO order with four waiters
- a repeat claim by the holder
- release by a stacker that doesn't hold the lift
- heartbeats, and the boundary at exactly the lease and 1 ns past it
- handover on expiry, and that the new holder's lease starts when it's granted
- a stale release that leaves the new holder alone, and that the fault stops once the stacker claims again
- `poll()` with no holder, and expiry being raised only once
- three unchanged `Stacker`s running 600 transfers with no overlap

## Decisions the ticket doesn't settle
1. **Risk for the motion team until they add heartbeats:** `src/stacker.cpp` compiles and works unchanged, but it never sends a heartbeat and ignores what `release()` returns. Any `move()` that takes longer than 2 s will now have the lift taken away mid-motion. The control loop will then raise `LIFT_LEASE_EXPIRED`, followed by `LIFT_STALE_RELEASE` when that stacker calls `release()`. They should know this before it's deployed, or the default lease should be set to cover the longest move.
2. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does.
3. **`waiting()` drops a stacker as soon as it's granted the lift,** even if its thread hasn't woken up yet. This keeps `holder()` and `waiting()` consistent with each other.
4. **`LIFT_STALE_RELEASE` is raised on every stale release,** not just the first, until that stacker calls `claim()` again. A release by a stacker that never lost a lease returns `false` with no fault.
5. **If the same stacker ID calls `claim()` from two threads while not holding the lift,** both calls are queued separately. The ticket doesn't cover this case.