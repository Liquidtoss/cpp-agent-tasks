I've rewritten `LiftArbiter` to fix all three LIFT-214 problems. It builds without warnings, and both the existing test and my new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. Nothing is committed, and I removed the build folders afterwards.

## Changes

- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. When the lift is handed on, it goes to the front of the queue. If the holder calls `claim()` again, it returns straight away and keeps its grant.
- **Leases:** the constructor takes a `lease` argument (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery:** `poll()` only holds the lock briefly and never waits for the lift. If more than `lease` has passed (exactly `lease` still counts as valid), it takes the lift away, grants it to the next waiting stacker, and then raises `LIFT_LEASE_EXPIRED`. The message names the stacker, how long it went without a heartbeat, and the lease length.
- **Stale releases:** `release()` now returns `bool` and does nothing unless the caller holds the lift. That fixes report 3, where a stacker released the lift while another was using it. If the caller lost the lift through lease expiry and hasn't called `claim()` since, `release()` also raises `LIFT_STALE_RELEASE`.
- **Faults:** both fault codes are raised after the lock is released, as `CONTRIBUTING.md` requires. The tests check this with a fault log that calls back into the arbiter.
- **Motion team code:** `src/stacker.cpp` compiles and works unchanged; it just ignores the new `bool` from `release()`. I left `[[nodiscard]]` off so their build doesn't start showing warnings.
- **Tests:** the new file covers:
  - grant order with five stackers
  - re-claim by the holder
  - releases by a stacker that doesn't hold the lift
  - the exact lease boundary and heartbeats
  - an expired holder being replaced while others wait, and the new holder getting a fresh lease
  - stale releases, and the stale state clearing after a new `claim()`
  - a multi-threaded run with six `Stacker`s and a polling thread, checking that two stackers are never on the lift at once

## Decisions the ticket doesn't settle

1. **Timing of a grant:** a stacker counts as granted (and its lease starts) as soon as it is chosen, not when its thread wakes up in `claim()`. It stops counting toward `waiting()` at that moment. In rare cases its lease could expire before its `claim()` returns; `claim()` still returns, and the stacker's next `heartbeat()` or `release()` returns `false`.
2. **Re-claim doesn't renew the lease:** when the holder calls `claim()` again, the lease is not restarted. Only `heartbeat()` does that.
3. **The stale fault repeats:** every `release()` by an expired stacker raises `LIFT_STALE_RELEASE` until it calls `claim()` again.
4. **One stacker id, two threads:** if two threads claim with the same id, both join the queue separately. Nothing stops this.
5. **Invalid leases:** a zero or negative `lease` isn't rejected.

**Before the motion team ships:** `Stacker` doesn't send heartbeats yet, so any tray move longer than 2 s will now have the lift taken away mid-move and raise `LIFT_LEASE_EXPIRED`. Their heartbeat change, or a longer lease on the machine, has to go out with this fix or before it.