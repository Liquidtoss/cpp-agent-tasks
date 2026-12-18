`LiftArbiter` now serves waiting stackers in the order they called `claim()`, uses leases with `heartbeat()` and `poll()`, and ignores releases from stackers that no longer hold the lift. It builds with no warnings. The existing test and a new one pass in normal, AddressSanitizer and ThreadSanitizer builds. I didn't edit any file another team owns, and I haven't committed anything.

**Before you deploy:** `src/stacker.cpp` doesn't send heartbeats yet. With the default 2 s lease, any tray move longer than 2 s will lose the lift and raise `LIFT_LEASE_EXPIRED`, and the next stacker will get the lift while the move is still running. Until the motion team adds heartbeats, either build the arbiter with a lease longer than the slowest move or wait for their change to go in first.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. When the lift is freed (by `release()` or `poll()`), it goes straight to the first stacker in the queue, so a stacker that just released can't jump ahead. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes the new `lease` argument (default 2 s). A lease starts when the lift is granted, including when it's handed to a waiting stacker. `heartbeat(id)` restarts it for the holder and returns `false` for anyone else.
- **Recovery:** `poll()` only takes the lock briefly and never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away and hands it to the next waiting stacker. Then, after unlocking, it raises `LIFT_LEASE_EXPIRED`. The message names the expired stacker and, if there is one, the stacker that got the lift.
- **Stale releases:** `release()` returns `bool`, and a release from a non-holder changes nothing (this fixes report 3). If the stacker lost the lift through lease expiry, it also raises `LIFT_STALE_RELEASE`, after unlocking.
- `waiting()` is now the length of the queue.

**`tests/test_arbiter_lease.cpp` (new):** tests use a fake clock, and a fault log that calls back into the arbiter from `raise()` to show that doesn't deadlock. They cover:
- five blocked stackers being served in claim order;
- a re-claim by the holder not blocking or restarting the lease;
- the lease boundary: exactly `lease` keeps the lift, one nanosecond more loses it;
- heartbeats from the holder, a non-holder and an expired holder;
- a faulted holder's lift being handed to a waiting stacker;
- stale releases;
- three unchanged `Stacker`s doing 600 transfers concurrently.

## Decisions the ticket doesn't settle
1. **Repeated stale releases:** a stacker stays marked as expired until it next calls `claim()`, so each stale `release()` before that raises `LIFT_STALE_RELEASE` again. The alternative is to raise it only once.
2. **No fault for other wrong releases:** a release from a stacker that never held the lift (or already released it) returns `false` without raising a fault. Only lease-expiry cases raise one, as the ticket says.
3. **Re-claim doesn't renew the lease:** a holder's repeated `claim()` keeps the original lease; only `heartbeat()` restarts it.
4. **Expired while waking up:** if a stacker is granted the lift and its lease expires before its thread wakes, `claim()` still returns, and the stacker then finds it doesn't hold the lift (its `heartbeat()`/`release()` return `false`). The alternative would leave it blocked forever.
5. **Clearing the expired mark:** `claim()` clears it as soon as it's called, not when the lift is granted. So a stale `release()` from that stacker while it waits in the queue raises no fault.
6. **Duplicate claims:** if two threads call `claim()` with the same id while that stacker doesn't hold the lift, both are queued separately. Nothing in the ticket says what should happen there.
7. **Not handled:** destroying the arbiter while stackers are still blocked in `claim()`. This was already unsafe before the change.