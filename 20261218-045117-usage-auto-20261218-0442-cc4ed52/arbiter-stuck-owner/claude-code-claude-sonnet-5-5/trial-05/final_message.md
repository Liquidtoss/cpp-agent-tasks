I changed `LiftArbiter` to meet all five requirements. The build succeeds, and the existing test and my new tests pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build. `stacker.cpp` and the other teams' files are untouched. A `build/` directory is left in the tree and isn't committed.

**What changed**
- **First come, first served:** blocked `claim()` calls now wait in a queue and are served in arrival order. A holder that calls `claim()` again returns immediately and keeps its grant. Releases and lease expiry hand the lift straight to the next waiter, so a stacker that just released can't grab it back.
- **Leases and recovery:**
  - The constructor takes a `lease` argument (default 2 s).
  - `heartbeat(id)` restarts the lease and returns `true` only for the holder.
  - `poll()` takes the lift away once more than `lease` has passed, so exactly `lease` is still valid. It then raises `LIFT_LEASE_EXPIRED` naming the stacker, and grants the lift to the next waiter.
  - `poll()` never blocks, and faults are raised outside the lock.
- **Stale releases:** `release()` returns `bool` and leaves the grant alone if the caller isn't the holder. If the caller lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. That is the cause of the third field report.
- **Tests:** `tests/test_arbiter_lease.cpp` uses a fake clock and fault log. It covers FIFO order, re-claim by the holder, the lease boundary, heartbeats, expiry handoff, and stale releases.

**Decisions the ticket doesn't settle**
- A repeat `claim()` by the holder does not restart its lease.
- A lease starts at the moment of handoff, as seen by whoever hands over: `poll()` for an expiry, `release()` for a normal release.
- `LIFT_STALE_RELEASE` is raised on every stale `release()`, not just the first. Only a new `claim()` by that stacker clears its stale state.
- A `release()` by a stacker that never held the lift, or that lost it some other way, returns `false` with no fault.
- The existing `Stacker` never sends heartbeats. Once the control loop calls `poll()`, any transfer that holds the lift longer than 2 s will be revoked and raise a fault, until the motion team adds heartbeats. Don't enable `poll()` on the machine before then.