I've made the changes in `include/lift/arbiter.hpp` and `src/arbiter.cpp`. The build is clean and both tests pass, including under ThreadSanitizer. I didn't run an AddressSanitizer build. I removed the `build/` directory afterwards.

**Changes**
- **First come, first served.** Blocked `claim()` calls now queue up, and the lift goes to the longest waiter when it's released or its lease expires. `claim()` by the current holder returns immediately and keeps its grant. `waiting()` counts only the stackers still blocked in `claim()`.
- **Leases.** The constructor takes a `lease` argument, defaulting to 2 s. `heartbeat(id)` returns `true` and restarts the lease for the holder, and `false` for anyone else. The lease starts when the lift is granted.
- **Recovery.** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` still counts as valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. `poll()` never blocks.
- **Stale releases.** `release()` now returns `bool`. A release by a stacker that doesn't hold the lift returns `false` and changes nothing. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Fault locking.** Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Unchanged files.** `src/stacker.cpp` compiles and works as before, and I touched no other team's files.
- **Tests.** I added `tests/test_arbiter_lease.cpp`, which uses a manual clock and covers:
  - first-come-first-served order
  - re-claim by the holder
  - the exact-lease boundary
  - heartbeat
  - expiry with and without waiters
  - the stale release fault and its message
  - release by a stacker that never held the lift

**Decisions the ticket doesn't settle**
- **Stale-release flag.** It stays set until that stacker calls `claim()` again, so repeated stale releases each raise a fault.
- **Re-claim by the holder.** It does not restart the lease. Only `heartbeat()` does.
- **Stackers that don't heartbeat.** `src/stacker.cpp` doesn't send heartbeats yet, so a stacker holding the lift for more than `lease` can be expired once `poll()` is running. The motion team needs to add heartbeats first, or the lease needs to be raised until they do.
- **Expiry while waking.** If a lease expires after a waiter has been granted the lift but before it wakes, `claim()` still returns. That stacker then no longer holds the lift. This is only possible when the wake-up takes longer than the lease.
- **Duplicate waiters.** Two concurrent `claim()` calls with the same id each get their own place in the queue. I didn't add handling for that.