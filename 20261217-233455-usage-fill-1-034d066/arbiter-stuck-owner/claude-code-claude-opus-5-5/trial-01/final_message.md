I've reworked `LiftArbiter` to cover all three field reports. The build is clean with no warnings, and both tests pass in the normal, AddressSanitizer and ThreadSanitizer builds. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one new test file; no files owned by other teams were touched, and nothing is committed.

**One risk before this goes on the machine:** `Stacker` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) will lose the lift partway through. Either the motion team adds heartbeats first, or the line passes a lease longer than the slowest move until they do.

## Changes
- **First come, first served (report 1):** waiting stackers queue in the order their `claim()` started. On `release()` or expiry, the lift goes straight to the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of the others. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases (report 2):** the constructor takes a `lease` argument, default 2 s, so existing code still compiles. `heartbeat(id)` restarts the lease if `id` holds the lift and returns `false` otherwise. Each lease starts when the lift is granted, including when it's handed to a waiting stacker.
- **Recovery:** `poll()` takes the lift away only when *more than* `lease` has passed, raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and gives the lift to the next waiter. It only takes the internal lock briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` returns `bool`. A release by a stacker that doesn't hold the lift returns `false` and leaves the grant alone. If that stacker lost the lift through expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`. `src/stacker.cpp` ignores the return value and compiles unchanged.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. `waiting()` returns the number of stackers in the queue.
- **New test `tests/test_arbiter_lease.cpp`:** checks queue order with 5 waiters, no queue-jumping, a holder claiming again, the lease boundary (exactly `lease` is valid, 1 ns more expires), heartbeats, handover after expiry, stale release, and 4 unchanged `Stacker`s running 800 transfers alongside a constant `poll()` loop. The test's fault log reads the arbiter's state from inside `raise()`, which proves faults aren't raised while the lock is held.

## Decisions the ticket doesn't settle
1. **The holder claiming again doesn't restart its lease.** Only `heartbeat()` does, so a stuck loop of claims can't keep the lift forever.
2. **The stale-release fault repeats.** Every stale `release()` raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again, not just the first one.
3. **A plain wrong release is silent.** A `release()` by a stacker that never held the lift, or a second release, returns `false` without raising a fault.
4. **A stacker whose lease expired is not queued again automatically.** It has to call `claim()` again.
5. **No limits on the lease value.** A zero or negative lease isn't rejected; it just expires on the next `poll()`.
6. **Duplicate waits are allowed.** If the same stacker ID waits in `claim()` on two threads, it gets two places in the queue. I didn't add a guard for this.