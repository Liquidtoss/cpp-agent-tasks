I changed `LiftArbiter` to serve claims first-come-first-served and to take the lift back when a holder's lease runs out. It builds with no warnings. Both tests pass under AddressSanitizer/UBSan and under ThreadSanitizer.

## What changed
- **First come, first served:** `claim()` puts blocked stackers in a FIFO queue, and the lift is handed to the front one on release or expiry. A stacker that already holds the lift gets an immediate return from `claim()`.
- **Leases:** The constructor now takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and grants the lift to the next waiter. It never blocks, and exactly `lease` is still valid.
- **Stale releases:** `release()` returns `bool`. It returns `false` and leaves the grant alone if the caller isn't the holder. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift to expiry and hasn't called `claim()` since.
- **Locking:** `FaultLog::raise()` is only called after the mutex is released, as `CONTRIBUTING.md` requires.
- **Unchanged files:** I didn't touch `src/stacker.cpp` or any other team-owned file. It compiles and works as before.
- **Tests:** New file `tests/test_arbiter_lease.cpp` covers FIFO order, re-claim by the holder, the lease boundary, heartbeats, expiry handoff, and stale and unknown releases.

## Decisions the ticket didn't settle
- **Re-claim and the lease:** A `claim()` by the current holder does not restart the lease. Only `heartbeat()` does.
- **Repeated stale releases:** Every release by an expired stacker raises `LIFT_STALE_RELEASE` until it calls `claim()` again. I read "hasn't called `claim()` since" literally, so a second stale release raises a second fault.
- **Releases by unknown stackers:** A release from a stacker that never held the lift, or that has claimed since, returns `false` with no fault.
- **`waiting()`:** It counts stackers still queued. A waiter that has been granted the lift but hasn't woken up yet is not counted.
- **Duplicate claims:** I didn't handle two threads claiming with the same `StackerId` at once.
- **`Stacker` and leases:** `Stacker` doesn't send heartbeats yet, so a `move()` that runs longer than the lease will lose the lift. The motion team plans to add heartbeats.