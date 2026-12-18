`LiftArbiter` now serves claims first come, first served and has leases, a `poll()` that recovers an expired lift, and stale-release detection. The build is clean and both tests pass, including under ThreadSanitizer. I didn't run the AddressSanitizer build.

I didn't touch `src/stacker.cpp` or any other team-owned file. It compiles and works unchanged, because the new constructor argument has a default and it ignores `release()`'s new return value.

## What changed

- **FIFO:** each blocked `claim()` takes a ticket in a queue. `release()` and `poll()` hand the lift directly to the front ticket, so a stacker can't jump in at the moment the lift is freed. `waiting()` is the queue length.
- **Re-claim:** a `claim()` by the current holder returns immediately and leaves the grant unchanged.
- **Leases:** the lease starts when the lift is granted, and `heartbeat(id)` restarts it for the holder. `poll()` takes the lift away only when more than `lease` has passed, so exactly `lease` is still valid.
- **Expiry:** `poll()` raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Stale release:** `release()` returns `bool` and leaves the grant unchanged for a non-holder. It raises `LIFT_STALE_RELEASE` only if that stacker lost the lift to expiry and hasn't called `claim()` since.
- **Locking:** both fault codes are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **Tests:** the new `tests/test_arbiter_lease.cpp` uses a fake clock and covers:
  - FIFO order
  - the exact-lease boundary
  - heartbeat
  - expiry with and without waiters
  - stale and unrelated releases
  - a re-claim clearing the stale state

## Decisions the ticket didn't settle

- A re-claim by the holder does not restart its lease. Only `heartbeat()` does.
- `poll()` expires at most one holder per call, since the next stacker gets a fresh lease from the moment it's granted.
- A repeated stale `release()` raises the fault each time, until that stacker calls `claim()` again.
- A `release()` by a stacker that never held the lift, and didn't lose it to expiry, returns `false` with no fault.
- The `expired_` set holds one entry per stacker that lost the lift to expiry and hasn't claimed since. The ticket gave no stacker limit, so I didn't add one.
- I didn't mark `release()` `[[nodiscard]]`, because `stacker.cpp` ignores the result and would get a warning.