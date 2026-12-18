`LiftArbiter` now serves stackers in arrival order, uses leases with `heartbeat()` and `poll()`, and rejects stale releases. The project builds with no warnings. Both tests pass in the plain, AddressSanitizer and ThreadSanitizer builds, three runs each. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one new test file. `stacker.cpp` and the shared test are untouched; `stacker.cpp` ignores `release()`'s new `bool` return, so it compiles and works as before. Nothing is committed.

## Changes
- **Arrival order (report 1):** each `claim()` gets a sequence number when it starts and joins a queue. When the lift is released or a lease expires, it goes straight to the front waiter, so another stacker can't grab it in between. A stacker that already holds the lift gets an immediate return from `claim()` and keeps its grant and lease timer.
- **Leases and recovery (report 2):** there's a new constructor argument for the lease length (default 2 s). A lease starts when the lift is granted. `heartbeat(id)` restarts it for the holder and returns `false` for anyone else. `poll()` takes the lift back once more than the lease has passed (exactly the lease is still valid), raises `LIFT_LEASE_EXPIRED` naming the stacker, and hands the lift to the next waiter. `poll()` never waits on the condition variable.
- **Stale releases (report 3):** `release()` returns `bool` and only frees the lift if the caller holds it. A stacker that lost the lift through lease expiry and hasn't called `claim()` since also raises `LIFT_STALE_RELEASE`.
- **Fault raising:** faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. The test fault log calls back into `holder()` and `waiting()` to check this doesn't deadlock.
- **Tests:** `tests/test_arbiter_lease.cpp` covers:
  - arrival order with four waiting threads;
  - re-claim by the holder;
  - release by a stacker that doesn't hold the lift, and a double release;
  - heartbeats and the exact-lease boundary;
  - handing the lift on after expiry;
  - the new holder's lease starting at its grant;
  - the stale-release fault, which stops after the stacker claims again;
  - four `Stacker`s running at once.

## Decisions the ticket doesn't settle
1. **Expiry is checked only in `poll()`.** If the lease has run out but `poll()` hasn't run yet, the holder still holds the lift, so its `release()` succeeds and its `heartbeat()` restarts the lease.
2. **Every stale release raises a fault.** A stacker keeps its "lost by expiry" status, so each stale `release()` raises `LIFT_STALE_RELEASE`, not just the first. The status clears only when that stacker calls `claim()` again, so a stacker that is waiting in `claim()` gets `false` from `release()` and no fault.
3. **`waiting()` drops at grant time.** A stacker stops counting as waiting when it is granted the lift, which can be slightly before its thread wakes up.
4. **Message format.** The expiry message is "stacker N lease on the lift expired; lift granted to stacker M" (or "…lift is free"). The stale-release message is "stacker N released the lift after its lease expired".
5. **`poll()` with no waiters.** It frees the lift and still raises the fault.
6. **Same ID claiming from two threads.** Each call is queued and granted separately. I didn't add any special handling for this.

Until the motion team adds heartbeats, `Stacker::transfer_tray` sends none. Any move that holds the lift for more than 2 s will be revoked by `poll()` and logged as `LIFT_LEASE_EXPIRED`. Its later `release()` will then raise `LIFT_STALE_RELEASE`. If any current moves take that long, the default lease (or the lease set wherever the arbiter is constructed) needs to be long enough to cover them until the heartbeats ship.