I changed `LiftArbiter` to hand out the lift in arrival order and to recover from a faulted holder. The build is clean and both the existing and the new tests pass. They also pass under ThreadSanitizer. I didn't run the AddressSanitizer build. I didn't commit anything.

**What changed**
- **First come, first served.** Waiters are served in the order their `claim()` calls started, using a ticket queue. A `claim()` by the current holder returns immediately and keeps its grant. `release()` and `poll()` hand the lift straight to the next waiter, so `holder()` changes at the moment of the grant.
- **Leases.**
  - The constructor takes `lease` (default 2 s).
  - `heartbeat(id)` restarts the lease and returns `true` only for the holder.
  - A lease starts when the lift is granted.
- **Recovery.** `poll()` takes the lift away once more than `lease` has passed. Exactly `lease` is still valid. It grants the lift to the next waiter, then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. It never blocks, and the fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases.**
  - `release()` returns `bool`. A non-holder gets `false` and the grant is untouched. This fixes the case where a restarted stacker released the lift while another stacker was using it.
  - If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Counts.** `waiting()` counts only the stackers still blocked in `claim()`.
- **Files and tests.**
  - I didn't touch `src/stacker.cpp` or any other team's file.
  - The new tests are in `tests/test_arbiter_lease.cpp`. They cover FIFO order, re-claim, the exact-lease boundary, heartbeat, expiry handover, the fault text, and stale and unknown releases.

**Decisions the ticket doesn't settle**
- **Stacker code won't heartbeat yet.** `Stacker::transfer_tray` doesn't call `heartbeat()` until the motion team adds it. Any `move()` longer than the lease (2 s by default) will be revoked by `poll()`, and its later `release()` will raise `LIFT_STALE_RELEASE`.
- **Heartbeat after expiry.** A heartbeat from the holder still succeeds if the lease has run out but `poll()` hasn't run yet. It restarts the lease.
- **Re-claim doesn't renew.** A `claim()` by the current holder doesn't restart its lease.
- **Stale-release state.** The "lost the lift to expiry" state clears when that stacker calls `claim()`. Until then, every release by it raises `LIFT_STALE_RELEASE`. A release by a stacker that never held the lift, or that lost it some other way, returns `false` with no fault.
- **Duplicate claims.** A stacker that calls `claim()` from two threads at once gets two queue entries and two grants. The code doesn't guard against that.
- **Lease timing.** The lease is measured from the injected `Clock`. Expiry is only noticed when `poll()` runs, so with the 100 ms loop a holder can keep the lift up to about 100 ms past the lease.