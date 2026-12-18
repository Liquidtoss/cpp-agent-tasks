I've reworked `LiftArbiter` for LIFT-214. It builds, and both test executables pass in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 50 more times under ThreadSanitizer with no failures. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_lease.cpp`; no file owned by another team was touched. Nothing is committed.

## What changed

- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. When the lift is released or a lease expires, it goes straight to the stacker at the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of one already waiting. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes the new `lease` argument (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` is the holder.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker (and the next holder, if there is one), then grants the lift to the next waiter. It only takes the internal lock briefly and never waits for the lift.
- **Stale releases:** `release()` returns `bool`. A release from a stacker that doesn't hold the lift returns `false` and changes nothing. If that stacker lost the lift to lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes field report 3.
- **Faults:** both faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter, so raising under the lock would deadlock them.
- **Tests:** the new file covers claim order with 4 waiters, the release-then-reclaim case, a holder claiming again, the exact-lease boundary, expiry handing the lift to the next waiter, stale versus unrelated releases, `claim()` clearing the expired state, `poll()` not blocking, a non-positive lease being rejected, and 4 unchanged `Stacker`s doing 800 transfers.

## Decisions the ticket doesn't settle

1. **Lease expiry only happens in `poll()`.** If the lease has run out but `poll()` hasn't run yet, the holder still holds the lift: `heartbeat()` returns `true` and `release()` works normally.
2. **A holder calling `claim()` again doesn't restart its lease.** Only `heartbeat()` and a new grant do.
3. **`waiting()` counts only stackers not yet granted the lift.** A stacker counts as no longer waiting the moment the lift is handed to it, even if its thread hasn't woken up yet.
4. **The stale-release fault repeats.** Every release after expiry raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.
5. **A zero or negative lease is rejected:** the constructor throws `std::invalid_argument`.
6. **Rare edge case:** if a waiter is granted the lift and loses it to expiry before its thread wakes, its `claim()` returns without the lift instead of hanging. It would find out because `heartbeat()` returns `false`.
7. **Unspecified cases:** I didn't handle the same stacker ID being in two `claim()` calls at once, or the arbiter being destroyed while stackers are still waiting.

## Before deploying

`src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) will lose the lift partway through, with a `LIFT_LEASE_EXPIRED` and then a `LIFT_STALE_RELEASE` fault. Either the motion team's heartbeat change ships first, or the line runs with a longer lease or without `poll()` until it does.