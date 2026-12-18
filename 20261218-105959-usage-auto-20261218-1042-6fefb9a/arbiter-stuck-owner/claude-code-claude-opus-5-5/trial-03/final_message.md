I've changed `LiftArbiter` to cover all five requirements. The build is clean in a normal build and in both sanitizer builds (ThreadSanitizer, and AddressSanitizer with UndefinedBehaviorSanitizer). The existing tests and the new ones pass, and the new test file passed 50 repeated runs under ThreadSanitizer. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`; no file owned by another team was touched.

**One thing to sort out before this ships:** `stacker.cpp` doesn't send heartbeats yet. Once the control loop starts calling `poll()`, any tray move that holds the lift for more than 2 s will lose it in the middle of the move. Another stacker could then be given the lift while the first is still using it — the same kind of problem as report 3. Either the motion team adds heartbeats before `poll()` is turned on, or the lease is set well above the longest tray move.

## What changed
- **First come, first served (report 1):** each `claim()` gets a numbered ticket and joins a queue. `release()` and `poll()` hand the lift straight to the stacker at the front of the queue, so a stacker that releases and claims again can't jump ahead of others already waiting.
- **Leases and recovery (report 2):** the constructor takes a lease length (default 2 s). `heartbeat(id)` restarts the holder's lease. `poll()` only checks the time and never waits for the lift. If the lease has run out it takes the lift back, hands it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. Exactly `lease` is still valid.
- **Stale releases (report 3):** `release()` now returns `bool`, and a release by a stacker that doesn't hold the lift changes nothing. If that stacker lost the lift through lease expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter, so raising a fault while holding the lock would make them hang.
- `stacker.cpp` compiles unchanged and ignores the new return value of `release()`.
- **New tests** cover: queue order across four waiters, no queue-jumping, a repeat claim by the holder, release by a stacker that doesn't hold the lift, heartbeats and the exact lease boundary, hand-over after expiry plus the stale-release fault, `poll()` not blocking, and `Stacker` working against the new API. They use a test clock that only moves when the test advances it.

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does. It also clears that stacker's "lost the lift through expiry" mark.
2. **`waiting()` drops a stacker as soon as it is granted the lift**, even if its thread hasn't returned from `claim()` yet. At that moment `holder()` already reports it.
3. **If a lease expires before the granted stacker has even returned from `claim()`**, that `claim()` still returns. The stacker then simply isn't the holder, and its later `release()` is reported as stale. The alternative was that thread waiting forever.
4. **Every stale release raises the fault**, not just the first one, until that stacker calls `claim()` again.
5. **A stacker that calls `release()` while it is still waiting in `claim()`** gets `false`, no fault, and keeps its place in the queue.
6. **Fault message wording:** "stacker N lost the lift: lease expired without a heartbeat" and "stacker N released the lift after its lease had expired".
7. **A zero or negative lease isn't checked.** With such a value every `poll()` would expire the holder.