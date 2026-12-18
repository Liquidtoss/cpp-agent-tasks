I've reworked `LiftArbiter` to fix all three field reports. It builds cleanly, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 200 times under ThreadSanitizer and it never failed. Nothing is committed.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` takes a numbered place in a queue. When the lift is freed, it goes straight to the first stacker in line, so a stacker that releases and immediately claims again can't get ahead of one already waiting. A `claim()` by the current holder returns right away.
- **Leases:** the constructor has the new `lease` argument, defaulting to 2 s. The lease starts when the lift is granted and `heartbeat(id)` restarts it.
- **Recovery (report 2):** `poll()` only takes the lock briefly and never waits for the lift. When a lease has run out (strictly more than `lease`), it takes the lift away and hands it to the next waiting stacker, if any. It then raises `LIFT_LEASE_EXPIRED`, e.g. "stacker 1 lost the lift: no heartbeat for 2100 ms (lease 2000 ms)".
- **Stale releases (report 3):** `release()` returns `bool` and only takes effect if the caller holds the lift. The arbiter remembers which stackers lost the lift through expiry; such a stacker's release raises `LIFT_STALE_RELEASE`, and calling `claim()` clears that.
- Following `CONTRIBUTING.md`, faults are raised after the lock is released, and every wait on the condition variable uses a predicate.

**`tests/test_arbiter_lease.cpp`** (new) covers:
- service in claim order, and no queue jumping after a release;
- a repeat claim by the holder not blocking;
- heartbeat return values and lease restarts;
- a lease of exactly `lease` still being valid, and expiry 1 ms later;
- hand-over on expiry, with the new holder's lease starting at the grant;
- release by a non-holder, stale releases, and a release after claiming again;
- a full scenario where a stacker faults while holding the lift and two others finish their trays.

The fault log in these tests calls back into the arbiter, to check that raising a fault can't deadlock it.

`src/stacker.cpp` and the other teams' files are untouched; `Stacker` still compiles and simply ignores the new return value of `release()`.

## Decisions the ticket doesn't settle
1. **Repeat claim keeps the lease:** a `claim()` by the holder does not restart the lease; only `heartbeat()` does.
2. **When the lease starts on a hand-over:** at the moment the lift is handed over in `release()` or `poll()`, not when the waiting stacker's thread wakes up.
3. **What `waiting()` counts:** stackers still in the queue. A stacker that has been handed the lift but whose thread hasn't woken yet no longer counts.
4. **Late heartbeat:** a heartbeat that arrives after the lease ran out but before `poll()` notices still returns `true` and renews the lease, because the stacker still holds the lift.
5. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker claims again. A wrong release by a stacker that never lost the lift through expiry returns `false` without a fault.
6. **Claim order:** it is the order in which `claim()` calls get the arbiter's lock, which is effectively the order they start.
7. **Same stacker in the queue twice:** if two threads claim with the same id while another stacker holds the lift, both are queued.

**Before deploying:** `Stacker` doesn't send heartbeats yet, so any transfer longer than the 2 s default lease will be expired and the stacker's later release flagged as stale. The motion team's heartbeat change, or a longer lease passed in the meantime, should go in before or together with this.