I've changed `LiftArbiter` to cover all three field reports. The build is clean with no warnings, and both tests pass in the normal build and in the ThreadSanitizer and AddressSanitizer builds. I didn't commit anything, and I left the `build*` directories in place.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. `release()` and `poll()` hand the lift straight to the stacker at the front, so another stacker can't grab it while it's free (the cause of report 1). A `claim()` by the stacker that already holds the lift returns immediately.
- **Leases:** the constructor takes a lease length, defaulting to 2 s. The lease starts at the grant. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery (report 2):** `poll()` takes only the internal mutex briefly and never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, grants it to the next waiting stacker, and then raises `LIFT_LEASE_EXPIRED` with a message like "stacker 7 lost the lift: …".
- **Stale releases (report 3):** `release()` returns `bool` and only acts when the caller holds the lift. A stacker whose lease expired is remembered until its next `claim()`; a release from it in that state raises `LIFT_STALE_RELEASE`. As `CONTRIBUTING.md` requires, faults are always raised after the lock is released.
- `waiting()` returns the number of queued stackers.

**`tests/test_arbiter_lease.cpp` (new):** the fault log in this test calls back into the arbiter when a fault is raised, to check that this can't deadlock. The test covers:
- FIFO order with four waiters
- a repeat claim by the holder
- direct hand-off on release
- the exact lease boundary, and expiry 1 ms after it
- heartbeats from the holder and from other stackers
- the new holder's lease starting at its grant
- expiry with nobody waiting
- stale and non-stale releases, and `claim()` clearing the stale state
- a threaded check that four `Stacker`s and a control loop calling `poll()` never use the lift at the same time

`src/stacker.cpp`, the other teams' headers and `test_arbiter_basic.cpp` are unchanged.

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does. The ticket's wording ("keeps its grant") allows either.
2. **A stale release raises the fault every time,** not just the first time, until that stacker calls `claim()` again. That follows the ticket's "hasn't called `claim()` since" wording.
3. **A release by a stacker that never held the lift, or a second release, returns `false` without raising a fault.** Only releases after a lease expiry raise one.
4. **A stacker granted the lift while its thread is still waking counts as the holder,** not as waiting. If its lease expires before the thread runs, `claim()` still returns. It then simply finds that `heartbeat()` returns `false`, as if the lease had expired just after the grant.
5. **The same stacker ID claiming from two threads gets queued twice.** I didn't add a check for this.
6. **Needs action from the motion team:** `Stacker::transfer_tray` ignores `release()`'s return value, and it doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) will lose the lift partway through. Please flag this to them before `poll()` is wired in on the machine.