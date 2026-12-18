I've changed `LiftArbiter` to fix all three field reports: stackers now get the lift in arrival order, a stacker that dies holding the lift loses it once its lease runs out, and a stale release can no longer free the lift from the stacker using it. It builds without warnings, and both the old test and the new one pass in normal, address/UB-sanitizer and thread-sanitizer builds. I also ran the new test 20 times under the thread sanitizer with no failures. I didn't touch any file that `CONTRIBUTING.md` lists as owned by another team, and `src/stacker.cpp` compiles and works unchanged.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` takes a ticket and joins a queue. When the lift is released or taken away, the arbiter hands it straight to the first stacker in the queue, so a stacker that just released it can't grab it back ahead of the others. A `claim()` from the current holder returns at once.
- **Leases:** the constructor takes a `lease` that defaults to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery (report 2):** `poll()` takes the lift away only when more than `lease` has passed, so exactly `lease` is still valid. It never waits for the lift. It hands the lift to the next waiter and then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, after unlocking.
- **Stale releases (report 3):** `release()` returns `bool` and only releases if `id` holds the lift. The arbiter remembers which stackers lost the lift to expiry and haven't claimed since. A release from one of those raises `LIFT_STALE_RELEASE`, also after unlocking.
- `waiting()` is now the length of the queue.

**`tests/test_arbiter_lease.cpp` (new)** uses a manually driven clock and a fault log that calls back into the arbiter from `raise()`, which checks that raising a fault can't deadlock. It covers:
- arrival order with five waiters, and that a released stacker can't jump the queue
- a repeat claim by the holder
- heartbeats, and the lease limit at exactly `lease` versus 1 ms past it
- expiry handing the lift to the next waiter, whose lease starts at its own grant
- a stale release, and that it raises the fault only until that stacker claims again
- four real `Stacker`s in parallel, checking they never use the lift at the same time

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** It keeps both the grant and its current lease; only `heartbeat()` extends it.
2. **One `release()` frees the lift** however many times the holder called `claim()`. Claims don't stack up.
3. **The lift is handed over directly** on release or expiry, so `holder()` shows the next stacker right away, before its `claim()` has returned. Its lease starts at that moment.
4. **Wrong releases that aren't stale raise no fault.** A `release()` from a stacker that never held the lift, or that is still waiting in `claim()`, just returns `false`.
5. **When a stacker's "stale" status clears:** as soon as it calls `claim()` again, even while it is still waiting. A heartbeat from an expired stacker returns `false` and raises nothing.
6. **Fault message wording** is mine: "stacker N lease on the lift expired; lift taken away" and "stacker N released the lift after its lease expired".
7. **Same stacker in the queue twice:** if two threads claim with the same id at once, each is queued separately. I added no special handling.

**Before the motion team adds heartbeats:** `Stacker::transfer_tray` doesn't send any yet. With the 2 s default lease, any tray move longer than 2 s will now lose the lift once `poll()` is called. The next stacker would then be moving while the first is still on the lift, and the first one's release would be flagged as stale.