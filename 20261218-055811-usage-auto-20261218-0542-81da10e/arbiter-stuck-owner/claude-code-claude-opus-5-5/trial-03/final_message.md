`LiftArbiter` now serves waiting stackers first come, first served, gives the holder a lease, takes the lift back when that lease runs out, and rejects releases from stackers that no longer hold it. It builds with no warnings, and both tests pass in the normal, AddressSanitizer and ThreadSanitizer builds. I haven't committed anything.

**Before you deploy this:** `src/stacker.cpp` still doesn't send heartbeats. With the default 2 s lease, any tray move that takes longer than 2 s will lose the lift partway through, and `poll()` will hand it to the next stacker while the tray is still moving. Until the motion team adds heartbeats, either pass a lease longer than the slowest move, or ship this change together with theirs. I didn't edit their files.

## What changed

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
- **Queue order:** each `claim()` takes a numbered ticket. When the lift is released or a lease expires, it goes straight to the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of stackers already waiting. That was the cause of report 1.
- **Holder re-claiming:** `claim()` by the current holder returns immediately and keeps its grant and lease.
- **Leases:** there's a new `lease` constructor argument (default 2 s). The lease starts when the lift is granted. `bool heartbeat(id)` restarts it.
- **`poll()`:** if more than `lease` has passed, it takes the lift away, grants it to the next waiting stacker, and raises `LIFT_LEASE_EXPIRED` with a message like "stacker 7 lost the lift: lease of 2000 ms expired without a heartbeat". It only takes the arbiter's mutex briefly and never waits for the lift. This fixes report 2.
- **`release()`** now returns `bool` and only releases if the caller holds the lift. A stacker that lost the lift through lease expiry and hasn't called `claim()` since also gets a `LIFT_STALE_RELEASE` fault. This fixes report 3.
- **Faults** are raised only after the lock is released, as `CONTRIBUTING.md` requires.

**`tests/test_arbiter_lease.cpp` (new):** covers:
- grant order with five waiting stackers, and re-claiming by the holder
- a holder that releases and claims again queuing behind existing waiters
- the `release()` and `heartbeat()` return values
- a lease of exactly `lease` still counting as valid, and expiry 1 ms later
- heartbeat restarting the lease
- expiry handing the lift to the next stacker, whose lease starts at the handover
- a stale release leaving the current holder's grant alone
- three `Stacker`s running 600 transfers with no overlap

It uses a manual clock and a fault log that calls back into the arbiter from `raise()`, which would deadlock if a fault were raised under the lock.

## Decisions the ticket doesn't settle
1. **`waiting()`** counts stackers whose `claim()` hasn't been granted yet. A stacker stops counting as soon as it's granted, possibly a moment before its thread actually wakes up.
2. **Stale releases fault every time,** not just the first time, until that stacker calls `claim()` again ("hasn't called `claim()` since", read literally). Any `claim()` call clears this, including one that is still waiting.
3. **Other wrong releases don't fault.** A release by a stacker that never held the lift, or a second release, just returns `false`. Only releases after a lease expiry raise `LIFT_STALE_RELEASE`.
4. **Re-claiming doesn't renew the lease.** A `claim()` by the holder keeps its grant without restarting the lease; only `heartbeat()` does that.
5. **The new lease starts at the handover.** When the lift passes to the next stacker on release or expiry, that stacker's lease starts at the time of the `release()` or `poll()` call.
6. **Each expiry raises one fault.** `LIFT_LEASE_EXPIRED` is raised once per expiry, and `poll()` handles at most one expiry per call. A new holder starts with a fresh lease, so it can't also expire in the same call.
7. **No `[[nodiscard]]` on `release()`.** `stacker.cpp` ignores its result, and adding the attribute would have produced warnings in the motion team's code.

The `build/` directory from the normal build is left in the working tree, and the repository has no `.gitignore` covering it.