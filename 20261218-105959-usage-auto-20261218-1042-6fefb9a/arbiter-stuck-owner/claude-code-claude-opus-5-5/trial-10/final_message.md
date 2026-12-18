`LiftArbiter` now serves waiting stackers first come, first served, uses leases with `heartbeat()` and `poll()` recovery, and rejects releases from stackers that don't hold the lift. The build is clean with no warnings, and both tests pass in normal, AddressSanitizer and ThreadSanitizer builds, including repeated runs. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one new test file; nothing owned by another team was touched. I haven't committed anything.

**Before rollout:** the default 2 s lease applies to today's `Stacker` code, which never sends heartbeats. Any tray move that takes longer than 2 s will have its lift taken away by `poll()`, raising `LIFT_LEASE_EXPIRED` and, when it later releases, `LIFT_STALE_RELEASE`. Until the motion team adds heartbeats, either confirm every move finishes within 2 s or build the arbiter with a longer lease.

**What changed, by field report**
- **Starvation (report 1):** waiting stackers are kept in a queue in the order their `claim()` calls started. On `release()` or lease expiry the lift goes straight to the first stacker in the queue, so a stacker that releases and immediately claims again can't jump ahead of one already waiting. A `claim()` by the current holder returns immediately and keeps the grant.
- **Hang after a fault (report 2):** the constructor takes a lease (default 2 s). `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. `poll()` takes the lift away once more than the lease has passed (exactly the lease still counts as valid), raises `LIFT_LEASE_EXPIRED` naming the stacker, and passes the lift to the next waiter. `poll()` only takes the mutex briefly and never waits for the lift.
- **Wrong release (report 3):** `release()` returns `bool`, and a release from a stacker that doesn't hold the lift leaves the grant unchanged. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Fault reporting:** faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.

**Tests** are in `tests/test_arbiter_lease.cpp` and use a controllable fake clock. They cover:
- claim order with four waiters, and that a releasing stacker can't get straight back in;
- a repeat `claim()` by the holder (which does not restart the lease);
- heartbeats, and that exactly the lease is valid while 1 ms more expires it;
- the expiry fault's code and that its message names the stacker;
- handover on expiry, with the new holder's lease starting when it's granted;
- stale and non-holder releases, and that a new `claim()` clears the stale state;
- four threads running the unchanged `Stacker` code with only one on the lift at a time;
- a fault log that calls back into the arbiter, to check there's no deadlock.

**Decisions the ticket doesn't settle**
1. **Lease validation:** a lease of zero or less throws `std::invalid_argument`.
2. **Repeat `claim()` by the holder** does not restart the lease. Only the grant and `heartbeat()` do.
3. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. A stacker that never had its lease expire (for example, one releasing twice) gets `false` with no fault.
4. **Expired stacker sending a heartbeat:** it just gets `false` with no fault; only `release()` reports staleness.
5. **What `waiting()` counts:** a stacker stops counting as waiting the moment the lift is handed to it, even if its thread hasn't woken up yet.
6. **One `poll()` call revokes at most one lease.** The next holder gets a fresh lease, so it can't expire in the same call.
7. **Fault message wording:** "stacker N held the lift for more than X ms without a heartbeat; lift taken away" for expiry, and "stacker N released the lift after its lease had expired; release ignored" for stale releases.
8. **`LiftArbiter` can no longer be copied**, since waiting stackers point into it.
9. **Source compatibility:** callers that ignore `release()`'s return value still compile, so `src/stacker.cpp` builds unchanged. Any outside code that takes `&LiftArbiter::release` as a function pointer would need updating.