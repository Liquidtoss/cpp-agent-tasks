I've changed `LiftArbiter` to meet all five requirements. It builds without warnings, and both the existing test and my new one pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

## Changes

- **First come, first served:** waiters now queue and get the lift in the order their `claim()` calls started. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes `lease`, defaulting to 2 s. `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. The lease starts when the lift is granted, including when it's handed to a waiter.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away, raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and grants the lift to the next waiter. Exactly `lease` is still valid.
- **Stale releases:** `release()` returns `bool`. A release by a non-holder changes nothing and returns `false`. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Locking:** faults are raised after the mutex is dropped, as `CONTRIBUTING.md` requires.
- **Files:** the changes are in `include/lift/arbiter.hpp` and `src/arbiter.cpp`. I didn't touch `src/stacker.cpp` or any other team's files, and it compiles unchanged because it ignores `release()`'s return value.
- **Tests:** the new file is `tests/test_arbiter_lease.cpp`. It uses a manual clock to cover FIFO order with five threads, the re-claim, the exact-lease boundary, heartbeat, expiry and hand-off, both stale-release cases, and a re-claim after expiry.

## Decisions the ticket doesn't settle

- **Re-claim by the holder doesn't restart the lease.** Only `heartbeat()` does.
- **Stale-release fault repeats.** `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again, not just the first one.
- **Expiry with no waiters just frees the lift.** The expired stacker is still remembered for the stale-release check.
- **A stacker that is already waiting and calls `claim()` again from another thread** gets a second queue entry. I didn't handle that case specially.
- **Motion team risk:** `Stacker::transfer_tray` never sends heartbeats yet. Any `move()` that runs longer than the lease (2 s by default) will lose the lift mid-move, and its `release()` will then raise `LIFT_STALE_RELEASE`. They need to add heartbeats, or a longer lease must be passed in where the arbiter is constructed.
- **`poll()` has to be wired up.** Nothing in this repo calls `poll()` from the 100 ms control loop yet.