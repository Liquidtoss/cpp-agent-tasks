`LiftArbiter` now serves stackers in order, uses leases with `poll()` recovery, and rejects stale releases. The code builds with no warnings, and both the existing test and the new one pass in the plain build, AddressSanitizer/UBSan and ThreadSanitizer. I changed only `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one test file. No other team's files were touched, and nothing is committed.

**One thing to sort out before rollout:** `Stacker::transfer_tray()` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) loses the lift partway through. Its `release()` then returns `false` and raises `LIFT_STALE_RELEASE`. This should go live together with the motion team's heartbeat change, or with a longer lease until then.

**Changes**
- **First come, first served:** each `claim()` gets a ticket and joins a queue. `release()` and `poll()` hand the lift straight to the stacker at the front of the queue, so a stacker that just released can't grab it again ahead of someone waiting. This fixes report 1. A `claim()` from the current holder returns immediately.
- **Leases:** the constructor takes a lease length, defaulting to 2 s. The lease starts on every grant and `heartbeat(id)` restarts it. All time comes from the injected `Clock`.
- **Recovery:** `poll()` only takes the mutex for a moment, never waits for the lift. If more than the lease has passed, it takes the lift away and hands it to the next waiter. It then raises `LIFT_LEASE_EXPIRED` after unlocking. The message names the stacker, how long it went without a heartbeat, and who got the lift next. This fixes report 2.
- **Stale releases:** `release()` returns `bool`, and a call from a stacker that doesn't hold the lift changes nothing. This fixes report 3. If that stacker lost the lift through expiry, it also raises `LIFT_STALE_RELEASE`. Faults are always raised after the lock is released.
- **`waiting()`** returns the number of stackers in the queue.
- **New test `tests/test_arbiter_lease.cpp`:** it uses a fake clock and a fault log that calls back into the arbiter, to catch deadlocks. It covers:
  - claim order and direct handoff;
  - a holder claiming again;
  - the lease boundary (exactly the lease is still valid, 1 ms more expires it);
  - heartbeat results;
  - an expired holder's lift passing through several waiters in turn;
  - stale releases versus releases from stackers that never held the lift;
  - a stress run of four `Stacker`s alongside a polling thread, checking only one is ever on the lift.

**Decisions the ticket doesn't settle**
1. **When a lease is taken away:** only `poll()` does it. A heartbeat that arrives after the lease has run out but before the next `poll()` still succeeds and keeps the lift.
2. **Holder claiming again:** this keeps the grant but doesn't restart the lease; only `heartbeat()` does that.
3. **Repeated stale releases:** every stale `release()` raises the fault, until that stacker calls `claim()` again. A `release()` from a stacker that never held the lift, or a second release after a normal one, returns `false` with no fault.
4. **When the expired mark clears:** as soon as a stacker *calls* `claim()`, even while it's still waiting in the queue.
5. **Same stacker queued twice:** if one stacker ID calls `claim()` from two threads while it doesn't hold the lift, both calls queue as separate entries. Nothing prevents this.
6. **Fault wording:** the exact text of both fault messages is my own choice, and the operator console team may want to review it.