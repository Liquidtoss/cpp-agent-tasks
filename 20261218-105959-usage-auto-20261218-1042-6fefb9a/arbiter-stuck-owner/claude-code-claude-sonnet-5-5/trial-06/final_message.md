I changed `LiftArbiter` to meet all five points in the ticket. The project builds, and both test executables pass. The new one is `tests/test_arbiter_lease.cpp`. They also pass under ThreadSanitizer; I didn't run the AddressSanitizer build.

**What changed** (in `include/lift/arbiter.hpp` and `src/arbiter.cpp`):
- **First come, first served:** `claim()` now puts each caller in a queue and waits for its own place, so stackers get the lift in the order their `claim()` calls started. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases:** The constructor takes a `lease` (default 2 s). `heartbeat(id)` restarts the lease if `id` holds the lift and returns whether it did. The lease starts when the lift is granted, including when it passes to a waiter.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed, and exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `bool`. A release by a non-holder returns `false` and leaves the grant alone. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Locking and files:** Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. I didn't edit `stacker.cpp` or any other file owned by another team.

**Decisions the ticket doesn't settle:**
1. **Lease and `claim()`:** A repeat `claim()` by the holder does not restart its lease.
2. **`waiting()`:** It counts only queued stackers. A stacker that has just been granted the lift but hasn't woken up yet no longer counts.
3. **Stale marker:** The "lost the lift" marker stays until that stacker calls `claim()` again. Repeated stale releases each raise a fault.
4. **Late heartbeat:** A `heartbeat()` from the holder after its lease has run out but before `poll()` runs still succeeds and saves the lift. Expiry only happens inside `poll()`.
5. **No waiters on expiry:** If nobody is waiting when the lease expires, the lift becomes free and the fault is still raised.
6. **Stacker timing:** `Stacker::transfer_tray` never sends heartbeats, so any move longer than 2 s will be cut off once `poll()` is running. The motion team needs to add heartbeats before `poll()` goes into the control loop.
7. **Build directory:** I left an untracked `build/` directory in the repo.