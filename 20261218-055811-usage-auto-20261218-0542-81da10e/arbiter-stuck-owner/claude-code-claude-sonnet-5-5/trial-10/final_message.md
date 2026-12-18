I've changed `LiftArbiter` to meet all five requirements. The build is clean, and the existing basic test and the new `tests/test_arbiter_lease.cpp` both pass. They also pass under ThreadSanitizer. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp` or any other file owned by another team.

## Changes
- **First come, first served:** Blocked `claim()` calls are queued and served in the order they started. When a stacker releases or its lease expires, the lift goes straight to the next waiter. A `claim()` by the current holder returns immediately and leaves its lease as it was.
- **Leases:** The constructor now takes a lease length, defaulting to 2 s, so the motion team's existing two-argument construction still compiles. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away once more than the lease has passed. A lease of exactly the lease length is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks, and it raises the fault after releasing the lock, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` now returns `bool`. A call from a non-holder returns `false` and leaves the grant unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Tests:** The new tests cover first-come ordering, a re-claim by the holder, the exact lease boundary, heartbeats, expiry handoff, both fault codes, and stale releases.

## Decisions the ticket doesn't settle
- **Stacker moves longer than the lease:** `Stacker` never sends heartbeats yet. Any move that takes longer than the lease will lose the lift if `poll()` is running, and that stacker's `release()` will raise `LIFT_STALE_RELEASE`. This stays true until the motion team adds heartbeats.
- **Re-claim by the holder:** It does not restart the lease. Only `heartbeat()` does.
- **When stale-release tracking clears:** The "lost the lift to expiry" record clears when the stacker next *starts* `claim()`, not when it is granted the lift. Repeated stale releases each raise the fault.
- **No fault for other stale releases:** A `release()` from a stacker that never held the lift, or that already released it, returns `false` with no fault.
- **`waiting()` timing:** A stacker that has just been granted the lift but hasn't yet returned from `claim()` is no longer counted as waiting. `holder()` already shows it as the holder.
- **Same stacker in two claims:** If the same stacker ID has two `claim()` calls blocked at once, each is queued and granted separately. I didn't treat that as an error.