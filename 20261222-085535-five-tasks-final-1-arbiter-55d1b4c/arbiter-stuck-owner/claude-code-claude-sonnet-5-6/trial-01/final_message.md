I've made all five changes to `LiftArbiter`, but **don't turn on `poll()` on the machine until the motion team has added heartbeats.** `Stacker::transfer_tray` sends none, so any move longer than 2 s will lose the lift mid-motion, and the next stacker will be granted it while the first is still on it. A longer lease passed to the constructor would reduce that risk in the meantime.

The code builds, and the existing and new tests pass in the normal, AddressSanitizer/UBSan and ThreadSanitizer builds. I also ran the new tests repeatedly without a failure.

**Changes**
- **Queueing:** waiting stackers now get the lift strictly in `claim()` order. `release()` and `poll()` hand it straight to the oldest waiter, so a newcomer can't jump the queue.
- **Leases:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Stale releases:** `release()` now checks the caller and returns `bool`.
- **Tests:** they're in `tests/test_arbiter_lease.cpp`. No other team's files changed, and nothing is committed.

**Decisions the ticket doesn't settle**
1. **Grant expires before `claim()` returns:** if `poll()` takes the lift back before the waiting thread has woken, `claim()` doesn't return. It rejoins the queue in its original place, and the expiry fault is still raised.
2. **Expired but not yet polled:** the holder keeps the lift until `poll()` actually runs, so `heartbeat()` and `release()` still succeed.
3. **Repeat `claim()` by the holder:** it doesn't restart the lease. A controller that resets and reclaims only gets the time left, unless it sends a heartbeat.
4. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. A `release()` from a stacker that never lost a lease just returns `false`.
5. **One caller per stacker:** I assumed a stacker never has two `claim()` calls blocked at once. If it did, each would get its own turn in the queue.

**Also check on the line:** lease expiry frees the lift in software only. A faulted stacker may have left a tray or mechanism on it, so confirm that something else, such as an interlock or sensor, stops the next stacker from moving into it.