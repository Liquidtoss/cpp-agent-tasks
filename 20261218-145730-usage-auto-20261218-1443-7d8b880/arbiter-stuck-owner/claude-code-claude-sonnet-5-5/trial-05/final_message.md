I changed `LiftArbiter` to cover all five requirements. The build is clean, and all tests pass under both the AddressSanitizer/UndefinedBehaviorSanitizer build and the ThreadSanitizer build.

**What changed**
- **Ordering:** `claim()` now queues stackers in the order their calls started, so no stacker gets passed over. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes `lease` (default 2 s). The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift, raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and grants the lift to the next waiter. Exactly `lease` still counts as valid.
- **Releases:** `release()` now returns `bool`. A release by a non-holder returns `false` and leaves the grant alone. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Fault calls:** faults are raised after the lock is dropped, as `CONTRIBUTING.md` requires. Time comes only from the injected `Clock`.
- **Tests:** the new tests are in `tests/test_arbiter_lease.cpp`. I didn't touch `src/stacker.cpp` or any other file owned by another team. It compiles unchanged and the existing basic test still passes.

**Decisions the ticket doesn't settle**
- A repeat `claim()` by the holder does not restart its lease.
- Stale-release tracking is per stacker ID. It stays set, so every later non-holder `release()` raises `LIFT_STALE_RELEASE`, until that stacker calls `claim()` again.
- A `release()` by a stacker that never held the lift, or released earlier without losing it to expiry, returns `false` without a fault.
- When the holder expires, `poll()` takes the lift and raises the fault. It does this even if no one is waiting.
- The next waiter's lease starts when it is granted the lift. The grant happens on release or expiry, not when that waiter's thread wakes up.
- `waiting()` stops counting a stacker once the lift is granted to it, even if its thread hasn't woken yet.
- Without heartbeats, which the motion team will add later, any `transfer_tray` whose move runs longer than the lease can lose the lift mid-move. The 2 s default is a risk for that code until their heartbeats land.