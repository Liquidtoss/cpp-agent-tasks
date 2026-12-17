I've changed `LiftArbiter` to serve stackers in order, added leases with recovery, and made `release()` reject callers that don't hold the lift. It builds without warnings, and both the existing test and my new tests pass in plain, AddressSanitizer and ThreadSanitizer builds. I also ran the new test five more times under ThreadSanitizer with no failures. Nothing is committed, and I didn't touch any file `CONTRIBUTING.md` lists as owned by another team.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each blocked `claim()` joins a queue. When the lift is handed over, it goes straight to the stacker at the front of the queue. Before, every waiter was woken and they raced for the lift, which is how one stacker could lose for minutes. A stacker that releases and claims again now goes to the back of the queue. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes a `lease` argument (default 2 s). `heartbeat(id)` returns `true` and restarts the lease only for the holder. The lease starts when the lift is granted, not when the waiting thread wakes up.
- **Recovery (report 2):** `poll()` only holds the mutex briefly and never waits for the lift. When more than `lease` has passed (exactly `lease` is still valid), it takes the lift away and gives it to the next waiter or frees it. It then raises `LIFT_LEASE_EXPIRED` with a message like "stacker 7 lost the lift: no heartbeat for 2100 ms (lease 2000 ms); lift granted to stacker 8".
- **Stale releases (report 3):** `release()` returns `bool` and does nothing unless the caller holds the lift. If the caller lost the lift to lease expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. A test fault log that calls `holder()` and `waiting()` from inside `raise()` doesn't deadlock.
- `src/stacker.cpp` compiles and works unchanged; it simply ignores the new `bool` from `release()`.

**`tests/test_arbiter_lease.cpp` (new)** uses a fake clock and covers:
- the exact claim order with four waiters, and that a stacker that releases and claims again can't jump the queue
- a second `claim()` by the holder
- heartbeats
- the expiry boundary (exactly `lease` versus `lease` plus 1 ns) and handover to the next waiter
- the fault codes, and that the message names the stacker
- stale and wrong releases
- a faulted stacker holding the lift through `Stacker` code, with recovery by `poll()`
- a stress run with 6 stackers × 500 transfers and `poll()` called concurrently, checking that two stackers never hold the lift at once

## Decisions the ticket doesn't settle
1. **Before the motion team adds heartbeats:** `Stacker` doesn't call `heartbeat()` yet, so any tray move longer than 2 s will lose the lift once the control loop calls `poll()`. Until heartbeats ship, either don't call `poll()` in production or pass a longer lease. That rollout needs coordinating with the motion team.
2. **A second `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` restarts it, so code that keeps calling `claim()` can't hold the lift forever.
3. **Late heartbeats still count.** If the lease has run out but `poll()` hasn't run yet, the stacker still holds the lift, so `heartbeat()` returns `true` and restarts the lease.
4. **Stale state:** a stacker counts as stale from the moment it loses the lift to expiry until it next calls `claim()`. Every release in that window raises `LIFT_STALE_RELEASE`, not just the first. A wrong release by a stacker that never lost the lift returns `false` and raises nothing.
5. **`waiting()`** counts stackers that are queued and not yet granted. A thread that has been granted the lift but hasn't returned from `claim()` yet is not counted.
6. **What "claim order" means:** the order is the order in which calls get the arbiter's internal lock. Two calls that start at almost the same moment are effectively simultaneous.
7. **No checks added** for a zero or negative lease, or for two threads claiming with the same ID at once.