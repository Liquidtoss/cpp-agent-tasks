I've rewritten `LiftArbiter` to cover all three field reports. The build passes and both the existing test and my new one pass in plain, AddressSanitizer and ThreadSanitizer builds. The new test also passed 30 repeated runs in both the plain and ThreadSanitizer builds. I didn't commit anything.

**One thing to deal with before deploying:** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray transfer that holds the lift for more than 2 s (the default lease) will have the lift taken away mid-move. A fault will be raised and the next stacker will get the lift. Until the motion team adds heartbeats, either keep every transfer under the lease or build the arbiter with a longer lease.

## Changes
Only `include/lift/arbiter.hpp` and `src/arbiter.cpp` changed, plus one new test file. I didn't touch any file that `CONTRIBUTING.md` lists as owned by another team. `stacker.cpp` compiles unchanged and simply ignores the `bool` that `release()` now returns.

- **First come, first served:** each `claim()` gets a numbered ticket and joins a queue in that order. On `release()` or lease expiry, the arbiter hands the lift straight to the front of the queue, so a stacker that releases and immediately claims again can't jump ahead (report 1). A `claim()` by the current holder returns at once.
- **Leases:** the constructor takes an optional lease length, and `heartbeat(id)` restarts the holder's lease.
- **Recovery:** `poll()` only locks briefly and never waits for the lift. If more than the lease has passed, it takes the lift away, grants it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker (report 2).
- **Stale releases:** `release()` returns `bool` and only acts if the caller holds the lift. If the caller lost the lift through expiry and hasn't called `claim()` since, it raises `LIFT_STALE_RELEASE` (report 3).
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter, so a fault raised while holding the lock would deadlock them.
- **`tests/test_arbiter_lease.cpp`** uses a manual clock and covers:
  - the queue order, and a holder claiming again without jumping the queue
  - three busy stackers taking turns in strict rotation
  - a lease of exactly 2 s still counting as valid, and expiring 1 ms later
  - heartbeats restarting the lease
  - expiry handing the lift to the next waiter, and that waiter's lease starting at its grant
  - stale and non-stale wrong releases
  - the default lease length

## Decisions the ticket doesn't settle
1. **A holder calling `claim()` again doesn't restart its lease.** Only `heartbeat()` does.
2. **No early expiry check:** `heartbeat()` and `release()` still succeed for a holder whose lease has run out but who hasn't been removed by `poll()` yet. Only `poll()` takes the lift away, which matches the ticket's "returns `true` if `id` holds the lift".
3. **Expired before waking:** if a waiting stacker is granted the lift but its lease expires before its thread wakes up, `claim()` still returns rather than blocking forever. That stacker doesn't hold the lift, so its later `release()` returns `false` and raises `LIFT_STALE_RELEASE`. My tests don't hit this case because it's hard to trigger reliably.
4. **"Since" the expiry:** the stale-release marker is cleared as soon as `claim()` starts, not when it's granted. A stacker still waiting in a new `claim()` that calls `release()` gets `false` with no fault.
5. **No fault for other wrong releases:** releasing a lift you never held returns `false` silently. Only the expiry case raises `LIFT_STALE_RELEASE`.
6. **Duplicate IDs:** two threads using the same ID each queue separately. Lease timing is per grant, using the injected clock.
7. **Message wording:** the expiry fault reads "stacker N held the lift without a heartbeat for more than 2000 ms; lift taken away", and the stale fault reads "stacker N released the lift after its lease expired".