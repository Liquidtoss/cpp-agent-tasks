I changed `LiftArbiter` to grant the lift first come, first served, added leases with `heartbeat()` and `poll()`, and made `release()` check who is calling. The build has no warnings. `test_arbiter_basic` and the new `test_arbiter_lease` pass in the normal, ThreadSanitizer and AddressSanitizer builds, and the new test passed 50 runs in a row under ThreadSanitizer. I didn't touch the other teams' files, and `src/stacker.cpp` compiles and works without changes. Nothing is committed; a `build/` folder is left behind and isn't ignored by git.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` gets a numbered place in a queue. When the lift is freed, it goes straight to the first stacker in the queue, so a stacker that just released it can't take it back ahead of the others. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes `lease` (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it.
- **Recovery (report 2):** `poll()` only holds the arbiter's mutex briefly. If more than `lease` has passed, it takes the lift away, grants it to the next waiting stacker, and then raises `LIFT_LEASE_EXPIRED` after unlocking. The message is `"stacker N lost the lift: no heartbeat within X ms"`.
- **Wrong releases (report 3):** `release()` returns `bool` and does nothing unless the caller holds the lift. A stacker whose lease expired and hasn't called `claim()` since gets `LIFT_STALE_RELEASE`, raised after unlocking.
- `waiting()` returns the length of the queue.

**`tests/test_arbiter_lease.cpp` (new)** uses a test clock and a fault log that calls back into the arbiter. It covers:
- grant order with four waiting stackers;
- a stacker that releases and immediately claims again not jumping the queue;
- a lease of exactly `lease` still being valid, and `lease` + 1 ms expiring;
- heartbeat results;
- the fault codes and that their messages name the stacker;
- the next waiter getting the lift after an expiry, with a new lease;
- a stale release, which leaves the grant unchanged;
- a wrong release by a stacker that never held the lift, which raises no fault;
- a new `claim()` clearing the stale status.

## Things you should know first
- **Long transfers will lose the lift until the motion team adds heartbeats.** `Stacker::transfer_tray()` doesn't call `heartbeat()` yet, so with the default 2 s lease, any tray move over 2 s will have the lift taken away by `poll()` partway through. The other stacker then gets the lift, and the original stacker's `release()` raises `LIFT_STALE_RELEASE`. Until they ship heartbeats, either use a longer lease or check that the line's moves finish well under 2 s.

## Decisions the ticket didn't settle
1. **A holder's repeat `claim()` doesn't restart the lease.** Only `heartbeat()` does, so a stacker can't keep the lift by claiming over and over.
2. **The lease starts when the lift is handed over** in `release()` or `poll()`, not when the waiting thread wakes up.
3. **Once a stacker is granted the lift, it no longer counts in `waiting()`,** even if its thread hasn't woken up yet.
4. **Every stale release raises a fault**, not just the first one, until that stacker calls `claim()` again.
5. **A `release()` from a stacker that never held the lift, or is still waiting for it, returns `false` with no fault.** The ticket only asks for a fault in the expired-lease case.
6. **If the same stacker ID calls `claim()` from two threads before it holds the lift, each call waits its own turn.** The second one doesn't return early when the first is granted.
7. **`poll()` takes the arbiter's mutex briefly.** It never waits for the lift itself, which is how I read "must never block".
8. **The fault message wording is mine.** It names the stacker as `stacker N`.