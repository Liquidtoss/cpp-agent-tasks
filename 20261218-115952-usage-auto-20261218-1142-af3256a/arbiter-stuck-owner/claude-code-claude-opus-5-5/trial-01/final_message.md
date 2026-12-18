I changed `LiftArbiter` to fix all three field reports. It builds cleanly, and both tests (the existing one and my new one) pass in a normal build and under AddressSanitizer/UBSan and ThreadSanitizer. I also ran the new test 50 more times under ThreadSanitizer with no failures. I only touched `include/lift/arbiter.hpp`, `src/arbiter.cpp` and the new `tests/test_arbiter_lease.cpp`; no file owned by another team was edited, and `src/stacker.cpp` compiles and works unchanged.

## What changed

- **First come, first served (report 1):** stackers waiting in `claim()` now join a queue. When the lift is released or a lease expires, the arbiter hands it straight to the first stacker in the queue. A stacker that releases and immediately claims again goes to the back, so it can't jump ahead of stackers already waiting. A `claim()` by the current holder returns immediately.
- **Leases and `heartbeat()`:** the new constructor takes the lease length, defaulting to 2 s. A lease starts when the lift is granted, and `heartbeat()` restarts it only for the holder.
- **`poll()` (report 2):** if the holder's lease has run out, `poll()` takes the lift away and hands it to the next waiting stacker. It then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. Exactly `lease` still counts as valid. `poll()` never waits for the lift.
- **`release()` returns `bool` (report 3):** a release by a stacker that doesn't hold the lift returns `false` and leaves the grant alone. If that stacker lost the lift through lease expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both are raised only after the lock is released, as `CONTRIBUTING.md` requires. The test's fault log calls back into the arbiter to check this.
- **New tests** (`tests/test_arbiter_lease.cpp`, using a fake clock): queue order with five stackers, no jumping the queue, repeat claim by the holder, releases by non-holders, heartbeats, the exact-`lease` boundary, handing the lift on after expiry, stale releases, `poll()` with a valid lease, and the existing `Stacker` code working unchanged.

## Decisions the ticket doesn't settle

1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does, so a holder can't keep the lift just by calling `claim()` again.
2. **`waiting()` drops as soon as a stacker is given the lift,** a moment before its thread actually wakes up. I count only stackers still waiting for a grant.
3. **`LIFT_STALE_RELEASE` is raised on every stale release,** not just the first, until that stacker calls `claim()` again. A release by a stacker that never held the lift returns `false` and raises nothing.
4. **The lease length isn't checked.** Zero or a negative value is accepted, and then any `poll()` after time has moved on revokes the lift.
5. **Duplicate IDs:** if two threads use the same `StackerId`, a `claim()` from the second thread returns immediately while the first holds the lift. The ticket's rule treats the ID as the holder; stackers aren't expected to share IDs.

## Needs coordination before rollout

- **Motion team:** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any transfer longer than the lease (2 s by default) will lose the lift and raise `LIFT_LEASE_EXPIRED`, and its `release()` will then raise `LIFT_STALE_RELEASE`. Either their heartbeat change ships first, or the line should use a lease longer than the slowest transfer.
- **Platform team:** `release()` changed from `void` to `bool`. Calls that ignore the result still compile, but code that stores `&LiftArbiter::release` as a function pointer would not. Nothing in this repository does that.