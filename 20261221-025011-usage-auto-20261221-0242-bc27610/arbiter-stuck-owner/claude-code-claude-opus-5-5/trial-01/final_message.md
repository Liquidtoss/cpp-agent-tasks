I've changed `LiftArbiter` to grant the lift first come, first served, and added leases, `heartbeat()`, `poll()` and the stale-release checks. It builds without warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I didn't commit anything.

**Before rollout:** `src/stacker.cpp` doesn't send heartbeats yet. Once something calls `poll()`, any tray move that holds the lift for more than 2 s will lose it while the move is still running. The next stacker then gets the lift during that move, which is the field report 3 situation again, now caused by the arbiter. Until the motion team adds heartbeats, either don't call `poll()` or pass a lease longer than the slowest tray move.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **Order:** each `claim()` takes a numbered place in a queue. `release()` and `poll()` hand the lift straight to the front of the queue. The previous code freed the lift and let any woken thread grab it, which is how stackers got starved.
  - **Leases:** there is a new constructor argument for the lease length (default 2 s). Each grant records the time from the injected `Clock`, and `heartbeat()` resets it.
  - **`poll()`:** if more than one lease has passed since the grant or the last heartbeat, it takes the lift away, raises `LIFT_LEASE_EXPIRED` naming the stacker, and passes the lift on. It only takes the arbiter's mutex briefly and never waits for the lift.
  - **`release()`:** now returns `bool` and only frees the lift if the caller holds it. A stacker whose lease expired is remembered until its next `claim()`. If it calls `release()` before then, the call raises `LIFT_STALE_RELEASE`.
  - Faults are always raised after the lock is released, and `waiting()` returns the queue length.
- **`tests/test_arbiter_lease.cpp`** (new) covers:
  - waiters served in the order they claimed;
  - a stacker that releases and claims again can't jump ahead of waiters;
  - a second `claim()` by the holder returns immediately;
  - the lease boundary: exactly the lease length is still valid, 1 ms more expires;
  - heartbeats, including the holder losing the lift and another stacker waiting;
  - a new grant starting a new lease;
  - stale and wrong releases;
  - a fault log that calls back into the arbiter;
  - a 4-thread stress test checking that only one stacker uses the lift at a time.

`stacker.cpp`, the files owned by other teams and `test_arbiter_basic.cpp` are unchanged. `Stacker` ignores the new return value of `release()`, which is fine.

## Decisions the ticket doesn't settle
1. **Repeat `claim()` by the holder:** it doesn't restart the lease, because it isn't a new grant. Calls aren't counted either, so one `release()` frees the lift.
2. **`waiting()` drops as soon as the lift is handed over**, even if the woken thread hasn't returned from `claim()` yet.
3. **Releasing a lift you never held** returns `false` without a fault. Only a release after lease expiry raises `LIFT_STALE_RELEASE`. Every such release faults until that stacker calls `claim()` again, not just the first one.
4. **The same stacker ID claiming from two threads** queues twice, and each call is served in turn. I didn't treat this as an error.
5. **Fault message wording:** "stacker N lost the lift: no heartbeat within L ms" and "stacker N released the lift after its lease had expired".
6. **`release()` isn't `[[nodiscard]]`**, because the warning would fire in the motion team's `stacker.cpp`.
7. **No checks on the lease value:** I don't reject a zero or negative lease.