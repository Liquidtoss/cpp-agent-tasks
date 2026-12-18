I've made all the LIFT-214 changes to `LiftArbiter`, and I didn't touch any file owned by another team. Everything builds with no warnings. Both tests pass in the normal, ThreadSanitizer and AddressSanitizer/UBSan builds, five runs each. Nothing is committed.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** stackers blocked in `claim()` now wait in a queue in the order they called it. When the lift is released or a lease expires, it goes straight to the stacker at the front of the queue, so a newly arriving stacker can't jump ahead. That was the cause of field report 1. A `claim()` from the stacker that already holds the lift returns at once.
- **Leases:** the constructor takes a new `lease` argument (default 2 s). `heartbeat(id)` restarts the lease if `id` holds the lift. A lease starts whenever the lift is granted.
- **Recovery:** `poll()` takes the lift away if more than `lease` has passed since the grant or the last heartbeat. Exactly `lease` still counts as valid. It records the stacker, grants the lift to the next waiting stacker, then raises `LIFT_LEASE_EXPIRED` naming the stacker. It only takes the arbiter's internal lock briefly and never waits for the lift. This fixes field report 2.
- **Stale releases:** `release()` now returns `bool`, and it no longer frees the lift when called by a stacker that doesn't hold it. That was the cause of field report 3. If the caller lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Both faults are raised after the lock is released, as `CONTRIBUTING.md` requires. `waiting()` returns the length of the queue.
- `src/stacker.cpp` compiles and works unchanged; it just ignores the new return value of `release()`.

**`tests/test_arbiter_lease.cpp` (new)** uses a hand-driven clock and a fault log that calls back into the arbiter from `raise()`, as the real one may. It covers:
- the grant order with five waiting stackers;
- a repeat `claim()` by the holder;
- `heartbeat()` return values and the exact lease boundary;
- expiry handing the lift to the first waiter, with the fault message naming the stacker;
- the new holder's lease starting at its own grant;
- stale releases leaving the grant alone and raising the fault;
- a release by a stacker that never held the lift returning `false` with no fault;
- `claim()` clearing the stale state;
- four unmodified `Stacker`s doing 800 transfers with no overlap on the lift.

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart its lease.** Only `heartbeat()` and a new grant do, so a stacker can't keep the lift alive just by re-claiming.
2. **Expiry marks a stacker stale until its next `claim()`.** Repeated stale releases each raise `LIFT_STALE_RELEASE`. A `release()` from a stacker that never held the lift, or is only waiting for it, returns `false` without a fault.
3. **A stacker stuck in `claim()` still gets the lift.** If it faults while waiting, nothing removes it from the queue (the ticket has no cancel operation). It will be granted the lift, and the lease will then expire and pass it on. That costs one lease period but avoids a hang.
4. **The same stacker ID claiming from two threads is not rejected.** Each call queues separately and is served in order.
5. **`poll()` gives a newly granted stacker a full lease from the moment of hand-over.** This holds even if that stacker's thread hasn't woken up yet.
6. **The lease length isn't validated.** A zero lease means any time passing before a `poll()` revokes the lift.

**Before deploying:** `Stacker` doesn't call `heartbeat()` yet. Until the motion team adds it, any tray move longer than the lease (2 s by default) will have the lift taken away mid-move by `poll()`. Wait for their change, or pass a longer lease where the arbiter is built.