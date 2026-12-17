I've reworked `LiftArbiter` to fix all three field reports: stackers now get the lift in arrival order, a stacker that faults loses the lift when its lease runs out, and a stale `release()` can no longer free a lift someone else is using. The build is clean with no warnings. Both tests pass in the normal, AddressSanitizer and ThreadSanitizer builds, and the new test also passed 20 repeated runs under ThreadSanitizer. I left the changes uncommitted.

## Changes

- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **First come, first served:** `claim()` joins a queue. On release or lease expiry, the lift goes straight to the stacker at the front of the queue while still under the lock, so a stacker that arrives later can't jump ahead (that was the cause of report 1). A `claim()` by the current holder returns immediately.
  - **Leases:** the constructor takes a `lease` argument, defaulting to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it for the holder only.
  - **`poll()`:** if more than `lease` has passed since the grant or last heartbeat (exactly `lease` still counts as valid), it takes the lift away, marks that stacker as expired and gives the lift to the next waiting stacker. It then raises `LIFT_LEASE_EXPIRED`, naming the expired stacker and, if there is one, the new holder. It only holds the mutex briefly and never waits for the lift.
  - **`release()`** returns `bool` and only frees the lift if `id` holds it (report 3). A release by a stacker that lost the lift through expiry and hasn't called `claim()` since raises `LIFT_STALE_RELEASE`.
  - As `CONTRIBUTING.md` requires, faults are always raised after the lock is dropped.
- **`tests/test_arbiter_lease.cpp`** (new file) covers:
  - arrival order with 4 waiters;
  - a second `claim()` by the holder;
  - releases by stackers that don't hold the lift;
  - heartbeats and the boundary at exactly `lease`;
  - expiry handing the lift to a waiting stacker, with the new lease starting at the grant;
  - stale releases, and a new `claim()` clearing the expired mark;
  - a 4-thread contention test using the motion team's unchanged `Stacker` while `poll()` runs.

  Its fault log calls back into the arbiter, so a fault raised under the lock would deadlock the test. I didn't touch any file `CONTRIBUTING.md` assigns to another team.

## Decisions the ticket doesn't settle

1. **A second `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does. It also doesn't stack: one `release()` frees the lift.
2. **Plain misuse raises no fault.** A non-holder that never lost a lease (for example a waiter) gets `false` from `release()` and nothing else. `heartbeat()` from a non-holder, even an expired one, also just returns `false`.
3. **A stale release raises its fault only once.** The expired mark is cleared by the first stale `release()`, so repeating it returns `false` without another fault.
4. **The expired mark is cleared as soon as `claim()` starts**, not when that stacker is next granted the lift. So a release while it's still waiting is not counted as stale.
5. **`waiting()` stops counting a stacker as soon as it's granted the lift**, even if its thread hasn't woken up yet.
6. **Two threads using the same `StackerId` queue separately.** If one is waiting while the other holds the lift, it waits its turn rather than returning immediately.
7. **The fault message format** is my own wording, e.g. "Stacker 7 lost the lift: lease of 2000 ms expired; lift granted to stacker 8".
8. **`release()` is not `[[nodiscard]]`**, because `Stacker::transfer_tray` ignores the return value and the motion team's code must keep compiling cleanly.

## Things to raise with other teams

- The machine's control loop has to call `poll()` for leases to expire.
- Until the motion team adds heartbeats, `Stacker` only renews its lease by being granted the lift. Any `transfer_tray` move that holds the lift for more than 2 s will expire, raise `LIFT_LEASE_EXPIRED`, and let the next stacker take the lift while the move is still running. Their final `release()` will then raise `LIFT_STALE_RELEASE`. If any moves can take that long, either pass a longer `lease` for now or have the heartbeats added before this is deployed.