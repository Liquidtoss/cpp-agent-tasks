`LiftArbiter` now serves waiting stackers in order, supports leases with `heartbeat()` and `poll()`, and rejects releases from stackers that don't hold the lift. It builds without warnings. Both tests pass 20 times in a row in the normal, AddressSanitizer and ThreadSanitizer builds. I changed only `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one new test file; I didn't commit anything.

## Changes

- **First come, first served (report 1).** Each `claim()` takes a numbered ticket and waits in a queue. When the lift is released or taken away, it goes straight to the stacker at the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of the others. A `claim()` by the current holder returns at once and leaves its lease alone.
- **Leases and recovery (report 2).** The constructor takes `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift. `poll()` takes the lift away only when more than `lease` has passed, so exactly `lease` is still valid. It then hands the lift to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. `poll()` only takes the arbiter's mutex briefly and never waits for the lift.
- **Stale releases (report 3).** `release()` returns `bool` and changes nothing unless the caller holds the lift. A stacker that lost the lift through lease expiry and hasn't called `claim()` since also triggers `LIFT_STALE_RELEASE`.
- **Faults** are always raised after the lock is released, as `CONTRIBUTING.md` requires.
- **`src/stacker.cpp`** compiles and works unchanged; it just ignores the new return value of `release()`.
- **`tests/test_arbiter_lease.cpp`** (new) uses a fake clock. Its fault log calls back into the arbiter during `raise()`, so raising a fault under the lock would deadlock the test. It covers:
  - claim order with four waiters, and a releasing stacker that re-claims landing behind the existing waiters;
  - the lease boundary (exactly `lease` is valid, `lease` + 1 ms expires);
  - heartbeats from the holder and from other stackers;
  - hand-over to a waiting stacker on expiry, and the new holder's lease starting at that hand-over;
  - stale releases, releases by stackers that never held the lift, and a re-claim clearing the stale state;
  - a short run of three busy stackers using the unchanged `Stacker`.

## Decisions the ticket doesn't settle

1. **A lift taken away before the waiter wakes.** If a waiter is granted the lift but its lease expires before its thread runs, its `claim()` still returns. It then sees the loss through `heartbeat()` returning `false`, rather than blocking forever.
2. **Repeated stale releases.** Every stale `release()` raises `LIFT_STALE_RELEASE`, not just the first, until that stacker calls `claim()` again.
3. **Releases from stackers that never held the lift** (or released properly before) return `false` with no fault. The ticket only asks for a fault in the lease-expiry case.
4. **`waiting()`** drops as soon as the lift is handed to a waiter, even if that thread hasn't returned from `claim()` yet.
5. **Two threads using the same stacker ID** while neither holds the lift are queued as separate claims. The ticket doesn't define this case.
6. **No `[[nodiscard]]` on the new `release()` return value**, so the motion team's code, which ignores it, builds without new warnings.
7. **Rollout risk:** `src/stacker.cpp` doesn't send heartbeats yet. Until the motion team adds them, a tray move that holds the lift longer than the lease will be taken away by `poll()`, and its later `release()` will raise `LIFT_STALE_RELEASE`. Either use a lease longer than the slowest move or wait for their change before turning on `poll()`.