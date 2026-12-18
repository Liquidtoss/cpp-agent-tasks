`LiftArbiter` now serves stackers first come, first served, uses leases, recovers from a faulted holder, and rejects stale releases. The code builds without warnings, and both tests pass in the normal, ASan/UBSan and ThreadSanitizer builds. I also ran the new test 30 times under ThreadSanitizer with no failures. I only changed `include/lift/arbiter.hpp`, `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`; I edited none of the files another team owns, and nothing is committed.

## What changed

- **First come, first served:** stackers blocked in `claim()` wait in a queue in the order they called it. On `release()` or lease expiry, the lift goes straight to the stacker at the front, so a stacker that just released can't jump the queue. This fixes report 1. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes a `lease` argument (default 2 s). The lease starts when the lift is granted, including when it is handed to a waiting stacker. `heartbeat(id)` restarts it if `id` holds the lift and returns `false` otherwise.
- **Recovery:** `poll()` takes the lift back only when more than `lease` has passed; exactly `lease` is still valid. It never waits for the lift. It records the stacker as expired, gives the lift to the next waiting stacker (or frees it), then raises `LIFT_LEASE_EXPIRED` with the stacker's ID in the message. This fixes report 2.
- **Stale releases:** `release()` returns `bool`. A release by any stacker that doesn't hold the lift returns `false` and leaves the grant alone, which fixes report 3 (the old code released without checking who held the lift). If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. The tests' fault log calls back into `holder()` and `waiting()` to check this doesn't deadlock.
- **Tests:** the new file covers:
  - claim order with five waiters
  - a stacker that keeps reclaiming can't push ahead of an earlier waiter
  - a repeat `claim()` by the holder
  - `release()` and `heartbeat()` by a stacker that doesn't hold the lift
  - the exact lease boundary, and heartbeats restarting the lease
  - handing the lift to the next waiter on expiry, and the new lease starting at that grant
  - stale-release faults, which stop once the stacker claims again
  - a stress run with four unchanged `Stacker`s and `poll()` running at the same time
  - rejecting a zero lease

## Decisions the ticket doesn't settle

1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does.
2. **A lease of zero or less makes the constructor throw `std::invalid_argument`.**
3. **Every stale `release()` raises a fault**, not just the first, until that stacker calls `claim()` again.
4. **A `release()` that is merely wrong raises no fault.** For example, a stacker that never held the lift, or one that is still waiting, just gets `false`.
5. **`waiting()` counts stackers still queued.** A stacker that has been granted the lift but whose thread hasn't woken up yet is counted as the holder, not as waiting.
6. **A stacker whose lease expired keeps running.** If its `claim()` returned before the lease ran out, the arbiter can't stop its move; it only refuses its later heartbeat and release. Stopping the motion is up to the motion team.
7. **Two threads claiming with the same ID are queued separately.** I didn't merge them.

## Risk for the motion team

`Stacker::transfer_tray` doesn't send heartbeats yet. Until it does, any move longer than the lease (2 s by default) will:
- lose the lift partway through the move,
- raise `LIFT_LEASE_EXPIRED`, and
- raise `LIFT_STALE_RELEASE` when it calls `release()`,

while the next stacker is already given the lift. Their code still compiles and works unchanged otherwise. It's worth getting heartbeats in, or choosing a lease longer than the slowest move, before this ships.