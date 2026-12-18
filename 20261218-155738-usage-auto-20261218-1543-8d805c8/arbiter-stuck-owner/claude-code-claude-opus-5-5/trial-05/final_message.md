`LiftArbiter` now serves waiting stackers in the order they called `claim()`, uses leases, recovers in `poll()`, and rejects stale releases. The build has no warnings, and both the existing test and the new one pass in plain, ThreadSanitizer and AddressSanitizer/UBSan builds. Under ThreadSanitizer they also passed 30 runs in a row. I only edited `include/lift/arbiter.hpp`, `src/arbiter.cpp` and the new test file; `src/stacker.cpp` builds and works unchanged. Nothing is committed.

## Changes
- **First come, first served:** each blocked `claim()` joins a queue. When the lift is released or a lease expires, it goes straight to the front of the queue, so a stacker can no longer grab it again ahead of the ones waiting. This fixes report 1. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes a lease length (default 2 s). The lease starts when the lift is granted, including when it is handed to a waiting stacker, and `heartbeat(id)` restarts it.
- **Recovery:** `poll()` only takes the mutex briefly. If the lease has run out (strictly more than `lease`), it takes the lift away, remembers that stacker as having lost it, hands the lift to the next waiter, and then raises `LIFT_LEASE_EXPIRED` naming the stacker. This fixes report 2.
- **Stale releases:** `release()` returns `bool` and only frees the lift if the caller holds it, which fixes report 3. If a stacker that lost the lift calls `release()`, it raises `LIFT_STALE_RELEASE`.
- **Faults:** both faults are raised after the mutex is unlocked, as `CONTRIBUTING.md` requires. The test's fault log calls back into the arbiter to check this.
- **Tests:** `tests/test_arbiter_lease.cpp` covers:
  - claim order with five waiters, and a four-stacker run checking that two stackers never use the lift at once;
  - re-claim by the holder;
  - heartbeats, and the boundary (exactly `lease` is still valid, 1 ms more expires);
  - expiry handing the lift to a waiter, with the new lease starting at the grant;
  - stale and unknown-stacker releases;
  - that `poll()` doesn't block.

## Decisions the ticket doesn't settle
1. **The motion team needs heartbeats before this ships.** `Stacker::transfer_tray` never calls `heartbeat()`, so with the 2 s default any move longer than about 2 s will have the lift taken away mid-move, followed by a `LIFT_STALE_RELEASE` when it finishes. Their heartbeat work must land first, or we need a longer lease until then.
2. **Re-claiming doesn't extend the lease.** When the holder calls `claim()` again it keeps its grant, but the lease clock isn't restarted; only `heartbeat()` does that. Repeated claims also don't stack up: one `release()` frees the lift.
3. **`waiting()` counts only stackers not yet granted.** A stacker leaves the count as soon as the lift is handed to it, even if its thread hasn't woken up yet.
4. **The "lost the lift" mark lasts until the next `claim()`.** Every `release()` by that stacker before then raises `LIFT_STALE_RELEASE`, not just the first. A `release()` by a stacker that never held the lift returns `false` with no fault.
5. **Same-ID claims queue normally.** Two threads claiming with the same ID (and not holding the lift) each take a place in the queue.
6. **No check on the lease value.** A zero or negative lease isn't rejected; it just expires at the first `poll()` after time moves forward.
7. **A same-ID claim can't revive a lost lease.** If the stacker that lost the lift calls `claim()` while the new holder has it, it waits in the queue like any other stacker.