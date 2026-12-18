I've made the ticket's changes to `LiftArbiter`. The code builds, and both tests pass in the plain, ASan/UBSan and ThreadSanitizer builds. I also ran the new test 50 more times under ThreadSanitizer with no failures. I didn't touch any file owned by another team, and I haven't committed anything.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** stackers blocked in `claim()` wait in a queue in the order their calls started. On release the lift goes straight to the first stacker in the queue, so a stacker that calls `claim()` later can't take it first. If the lift is free and nobody is waiting, `claim()` takes it at once. A `claim()` by the current holder returns immediately and keeps its grant and lease.
- **Leases (report 2):** the constructor takes `lease`, defaulting to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it.
- **`poll()`:** if more than `lease` has passed, it takes the lift from the holder and hands it to the next waiting stacker, or frees it if nobody is waiting. It then raises `LIFT_LEASE_EXPIRED` with a message like "stacker 7 lost the lift…". It only holds the internal mutex briefly and never waits for the lift.
- **`release()` returns `bool` (report 3):** a release by anyone other than the holder returns `false` and leaves the grant alone. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the mutex is released, as `CONTRIBUTING.md` requires. The test's fault log calls `holder()` from inside `raise()` to show this doesn't deadlock.
- `waiting()` returns the number of stackers still queued in `claim()`.
- `src/stacker.cpp` compiles and works unchanged; it just ignores the new return value from `release()`.

**`tests/test_arbiter_lease.cpp` (new)**
It uses a test clock and covers:
- first-come order across five stackers;
- re-claim by the holder;
- release and heartbeat by a stacker that doesn't hold the lift;
- the lease boundary: exactly `lease` is still valid, 1 ms more expires;
- heartbeat restarting the lease, and a new holder's lease starting at its grant;
- expiry with and without someone waiting;
- stale releases, and that calling `claim()` again ends the stale state;
- report 2 end to end with `Stacker` objects driven by a 100 ms `poll()` loop.

## Decisions the ticket doesn't settle
1. **Lift handed straight to the next waiter.** I hand the lift directly to the next stacker rather than freeing it and letting everyone compete. That is what makes the order strictly first come, first served.
2. **Re-claim doesn't restart the lease.** A holder calling `claim()` again only keeps its grant; it has to call `heartbeat()` to extend it.
3. **What `waiting()` counts.** It counts stackers that haven't been granted the lift yet. A stacker that has just been granted but whose thread hasn't woken up is not counted.
4. **Same stacker queued twice.** If one stacker has several `claim()` calls blocked at once, they all return together when the first is granted. This shouldn't happen with one controller per stacker.
5. **Which non-holder releases raise a fault.** A non-holder release only raises `LIFT_STALE_RELEASE` after an expiry. In every other case it just returns `false`. Each stale release raises the fault again until that stacker calls `claim()`.
6. **Heartbeats from a stacker that lost the lift.** They return `false` and raise nothing.
7. **Lease values.** I don't check them, so a zero or negative lease makes `poll()` revoke the lift on any later tick.
8. **Fault message text.** The exact wording is my choice and is shown to the operator.
9. **Rollout risk.** `Stacker` doesn't send heartbeats yet, so after this change any tray move that takes longer than 2 s will lose the lift. That will raise `LIFT_LEASE_EXPIRED` and then `LIFT_STALE_RELEASE`, and the next stacker gets the lift while the move is still running. Either the motion team adds heartbeats first, or the arbiter is built with a longer lease until they do.