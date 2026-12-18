`LiftArbiter` now serves stackers first come, first served, expires leases, and rejects stale releases. The build is clean and both tests pass under AddressSanitizer/UBSan and under ThreadSanitizer. I didn't touch any files owned by other teams, and `src/stacker.cpp` compiles and works unchanged.

## What changed
- **FIFO.** `claim()` puts each waiter in a ticketed queue and grants the lift in arrival order. `waiting()` is the queue length. A `claim()` by the current holder returns immediately and keeps its grant and lease.
- **Leases.**
  - The constructor takes `lease`, defaulting to 2 s.
  - The lease starts when the lift is granted, and `heartbeat(id)` restarts it. It returns `true` only for the holder.
- **Recovery.** `poll()` takes the lift away when the lease has been exceeded. Exactly `lease` is still valid. It then grants the lift to the next waiter. It raises `LIFT_LEASE_EXPIRED` with the message "Stacker N lost the lift: lease expired". It never blocks.
- **Releases.**
  - `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged.
  - If that stacker lost the lift to expiry and hasn't called `claim()` since, `release()` also raises `LIFT_STALE_RELEASE`.
- **Faults.** Faults are raised outside the mutex, as `CONTRIBUTING.md` requires.
- **Tests.** The new `tests/test_arbiter_lease.cpp` covers FIFO order, holder re-claim, the exact-lease boundary, heartbeat, expiry handoff, and stale release with and without a later claim. `tests/test_arbiter_basic.cpp` is unchanged and still passes.

## Decisions the ticket doesn't settle
- A holder's re-`claim()` does not restart its lease. Only `heartbeat()` does.
- The stale-release flag stays set until that stacker calls `claim()` again, so repeated stale releases each raise a fault.
- The flag is per stacker id. If the expired stacker is itself waiting in `claim()` when it calls `release()`, the flag was already cleared and no fault is raised.
- A waiter that has just been granted the lift but hasn't woken yet no longer counts in `waiting()`.
- `heartbeat()` still returns `true` for a holder whose lease has run out but who `poll()` hasn't yet taken the lift from. It extends the lease.
- `src/stacker.cpp` doesn't send heartbeats yet. A `move()` that runs longer than the lease (2 s by default) will lose the lift until the motion team adds heartbeats.