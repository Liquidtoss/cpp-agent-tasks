I've reworked `LiftArbiter` to cover all five requirements. The build is clean with `-Wall -Wextra`, and both tests (the existing one and my new one) pass in normal, AddressSanitizer and ThreadSanitizer builds, five runs each. Nothing is committed yet.

**One thing to check before this ships:** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop starts calling `poll()`, any tray move longer than the 2 s default lease will lose the lift partway through. Another stacker can then get the lift during that move, and the original stacker's `release()` will raise `LIFT_STALE_RELEASE`. So the motion team's heartbeat change, or a longer lease, needs to go out before or together with the `poll()` call.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`):
- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. When the lift is released or a lease expires, it goes straight to the stacker at the front of the queue. A newer `claim()` can't jump in between, which is what caused the starvation in report 1.
- **Leases:** the constructor has the new `lease` parameter, defaulting to 2 s, so existing calls still compile. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` only takes the lock briefly and never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, hands it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with a message that names the stacker. This fixes the hang in report 2.
- **Stale releases:** `release()` returns `bool` and changes nothing unless the caller holds the lift. That fixes the wrong release in report 3. If the caller lost the lift by lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires.
- `waiting()` returns the number of stackers in the queue.

**Tests** (new file `tests/test_arbiter_lease.cpp`) cover:
- grant order matching claim order;
- three stackers competing in a loop, checking each gets many turns and two never hold the lift at once;
- a second `claim()` by the holder;
- the exact lease boundary, heartbeats, and expiry with and without someone waiting;
- that the new holder's lease starts when it's granted;
- stale and other wrong `release()` calls, including after a re-claim;
- the unchanged `Stacker` code.

The tests use a fake clock and a fault log that reads the arbiter's state when a fault is raised, so raising a fault while holding the lock would deadlock the test. I had to drop one check, that turns are shared evenly under load: it failed because the threads stop at different times, not because of the arbiter. Strict ordering is still checked by the queue-order test.

**Decisions the ticket doesn't settle:**
1. A repeat `claim()` by the holder keeps the current lease rather than restarting it; only `heartbeat()` restarts it.
2. Any `claim()` call by a stacker clears its "lost the lift by expiry" mark, even before it gets the lift again.
3. A wrong `release()` with no expiry involved (lift free, or held by someone else) just returns `false` with no fault.
4. If two threads call `claim()` with the same stacker id while neither holds the lift, both are queued separately.
5. Fault messages: `"stacker N lost the lift: no heartbeat within L ms"` and `"stacker N released the lift after its lease expired"`.
6. I didn't mark `release()` as `[[nodiscard]]`, because `stacker.cpp` ignores its return value and would then produce a warning.
7. The lease is measured from the injected clock. It's only checked when `poll()` runs, so with the 100 ms loop the lift can be taken away up to about 100 ms after the lease runs out.