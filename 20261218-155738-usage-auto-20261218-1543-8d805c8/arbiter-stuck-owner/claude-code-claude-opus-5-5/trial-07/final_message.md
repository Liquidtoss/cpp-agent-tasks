I've reworked `LiftArbiter` so stackers get the lift in claim order, a stacker that dies holding it loses it when its lease runs out, and late releases are rejected. It builds with no warnings, and both tests pass in the normal, ThreadSanitizer and AddressSanitizer builds. I also ran the new test 50 more times under ThreadSanitizer with no failures. I changed only `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_lease.cpp`; nothing is committed.

## Changes
- **First come, first served (report 1):** each `claim()` takes a numbered ticket and joins a queue. `release()` and `poll()` hand the lift straight to the stacker at the front, so a stacker that releases and claims again goes to the back of the line. A `claim()` from the current holder returns at once and keeps its grant and lease.
- **Leases:** the constructor takes the new `lease` argument (default 2 s). `heartbeat(id)` restarts the lease if `id` holds the lift. A lease starts when the lift is granted, including when it is handed over.
- **Recovery (report 2):** `poll()` takes the lift away when more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker (and who gets the lift next), then hands it on. It only takes the mutex briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` returns `bool` and does nothing if the caller doesn't hold the lift. If the caller lost the lift by lease expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- Both faults are raised after the lock is released. The test's fault log reads `holder()` and `waiting()` from inside `raise()` to check this doesn't deadlock.
- **Tests:** the new test covers claim order, re-claim by the holder, heartbeats, the exact-`lease` boundary, expiry handing the lift to a waiter, stale and plain wrong releases, `poll()` not blocking, and four `Stacker`s running unchanged.

## Decisions the ticket doesn't settle
1. **Leases are enforced only in `poll()`.** Between the deadline and the next poll (up to 100 ms), the holder can still heartbeat, release or re-claim, and those calls succeed.
2. **`LIFT_STALE_RELEASE` repeats.** Every stale release raises it until that stacker calls `claim()` again, not just the first one.
3. **A wrong release that isn't stale is silent.** It returns `false` without raising a fault, because the ticket only asks for a fault in the expiry case.
4. **Who counts as waiting.** `waiting()` drops a stacker as soon as the lift is handed to it, even if its thread hasn't woken yet; at that point `holder()` already shows it. The same stacker ID claiming from two threads at once gets two separate queue places.
5. **Re-claiming doesn't restart the lease.** Only `heartbeat()` does.

## Needs action from the motion team
`Stacker::transfer_tray()` doesn't send heartbeats. Any move longer than the lease (2 s by default) will now lose the lift partway through, and its `release()` will raise `LIFT_STALE_RELEASE`. Their planned heartbeat change, or a longer lease on the machine, should go in before this is deployed.