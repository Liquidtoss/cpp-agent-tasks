I changed `LiftArbiter` to do everything the ticket asks, in `include/lift/arbiter.hpp` and `src/arbiter.cpp`. I added `tests/test_arbiter_lease.cpp`. The build is clean and both tests pass in a normal build and under ThreadSanitizer. I didn't run the AddressSanitizer build.

## What changed
- **First come, first served:** `claim()` now queues waiters in call order. Release and `poll()` hand the lift straight to the front waiter, so the lease starts at that moment. A `claim()` by the current holder returns immediately and keeps the grant.
- **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` returns `true` and restarts the lease only for the holder.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never waits for the lift, and it raises the fault after unlocking, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`holder()` and `waiting()`:** they work as before, and `waiting()` counts the stackers blocked in `claim()`.
- **Files left alone:** `src/stacker.cpp` and the other teams' files are unchanged and still compile and work.
- **Tests:** a manual clock drives the lease tests. They cover:
  - FIFO order and the holder's repeat `claim()`;
  - the lease boundary, heartbeats and handoff after expiry;
  - the expiry and stale-release faults;
  - `poll()` when nobody is waiting.

## Decisions the ticket doesn't settle
- A repeat `claim()` by the holder doesn't restart its lease. Only `heartbeat()` does.
- Until the stacker calls `claim()` again, every stale `release()` from it raises `LIFT_STALE_RELEASE`, not just the first. A `release()` by a stacker that never held the lift, or whose lift was already released normally, returns `false` with no fault.
- Expiry freed the lift but the next grant starts a fresh lease from `poll()` time, not from when the waiter first queued.
- The existing `Stacker::transfer_tray()` never sends heartbeats. A move that takes longer than the lease will be revoked, and its `release()` will raise `LIFT_STALE_RELEASE`. The motion team needs to add heartbeats, as the ticket says.
- If one stacker calls `claim()` from two threads at once, the arbiter doesn't handle it. The queue entries are separate, but the stacker would hold the lift twice.