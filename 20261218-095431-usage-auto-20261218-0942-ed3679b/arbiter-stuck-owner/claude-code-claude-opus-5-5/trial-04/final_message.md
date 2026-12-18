`LiftArbiter` now serves stackers first come, first served, supports leases with `heartbeat()` and `poll()`, and refuses releases from stackers that don't hold the lift. All three field problems are covered. The plain, AddressSanitizer and ThreadSanitizer builds compile without warnings, and both tests passed 20 times in a row in each build. I didn't commit anything, and the files owned by other teams are untouched. `src/stacker.cpp` compiles and works as before.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **Waiting in line:** each blocked `claim()` joins a queue. When the lift is freed, it is handed directly to the first stacker in line, so a stacker arriving later can't jump ahead. This fixes report 1. A `claim()` by the current holder returns immediately.
- **Leases:** there is a new `lease` constructor argument (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift (returns `false` otherwise).
- **`poll()`:** if more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, gives it to the next stacker in line and raises `LIFT_LEASE_EXPIRED`. The message names the faulted stacker and, if there is one, the stacker that now has the lift. It never waits for the lift. This fixes report 2.
- **`release()` returns `bool`:** a release from a stacker that doesn't hold the lift returns `false` and changes nothing. This fixes report 3. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. The new tests check this with a fault log that calls back into the arbiter.

**`tests/test_arbiter_lease.cpp` (new)** uses a fake clock and covers:
- serving order, including that a stacker that releases and claims again goes behind a stacker already waiting;
- a re-claim by the holder keeping its grant;
- the lease edge (exactly `lease` still valid) and heartbeats;
- recovery handing the lift to the next stacker while a later one keeps waiting;
- that the new holder's lease starts when it gets the lift;
- stale releases and releases by stackers that never held the lift;
- expiry when nobody is waiting.

I first wrote a test asserting that three busy stackers get equal shares, but it failed about 1 run in 6 because exact shares depend on the OS scheduler. It is now a smoke test that only checks every stacker got the lift. Serving order is checked by the deterministic tests above.

## Decisions the ticket doesn't settle
1. **A holder's re-claim doesn't restart the lease.** I read "keeps its grant" as leaving the lease alone, so only `heartbeat()` renews it.
2. **Lease expiry while a stacker is still waking up.** If a waiting stacker is given the lift and its lease runs out before its thread wakes, `claim()` still returns. The stacker no longer holds the lift, so its `heartbeat()` returns `false` and its `release()` counts as stale.
3. **What `waiting()` counts.** It counts stackers still in line. A stacker that has been given the lift but whose `claim()` hasn't returned yet shows as `holder()`, not as waiting.
4. **Repeated stale releases.** Each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. A release from a stacker that never lost the lift through expiry returns `false` with no fault.
5. **Same stacker in line twice.** If two threads call `claim()` with the same stacker ID while it doesn't hold the lift, both join the line as separate entries.
6. **No fault for releasing a free lift.** A release from a stacker that never held the lift only returns `false`. The ticket asks only for the stale-release fault.

The motion team still needs to add `heartbeat()` calls to `Stacker`. Until then, any move that holds the lift for more than 2 s will have its lift taken away and reported as a fault. Check this before deploying, or pass a longer lease where the arbiter is created.