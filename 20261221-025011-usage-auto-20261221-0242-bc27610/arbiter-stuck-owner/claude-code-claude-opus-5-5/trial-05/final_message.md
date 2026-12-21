I've reworked `LiftArbiter` for all three field reports, and added tests. It builds with no warnings, and both tests pass in the normal, AddressSanitizer and ThreadSanitizer builds. The new test also passed 30 repeated runs under ThreadSanitizer. I deleted the build directories afterwards, and nothing is committed.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** `claim()` joins a queue. When the lift is freed, `release()` or `poll()` hands it straight to the first stacker in the queue, so a stacker that releases and immediately claims again goes to the back. If no one holds the lift and no one is waiting, `claim()` takes it at once. If the stacker already holds it, `claim()` returns right away.
- **Leases (report 2):** the constructor takes a `lease` (default 2 s). A lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery (report 2):** `poll()` only takes the lock briefly and never waits. If more than `lease` has passed since the grant or the last heartbeat, it takes the lift away, hands it to the next waiter and starts that stacker's lease. It then raises `LIFT_LEASE_EXPIRED` after unlocking, with a message like "Stacker 1 lost the lift: lease expired without heartbeat; lift granted to stacker 2".
- **Stale releases (report 3):** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, `release()` also raises `LIFT_STALE_RELEASE`. As `CONTRIBUTING.md` requires, faults are always raised after the lock is released.
- `waiting()` is now the length of the queue.

`src/stacker.cpp` and all other files owned by other teams are untouched. `Stacker` simply ignores the new `bool` from `release()`.

**`tests/test_arbiter_lease.cpp`** (new) covers:
- the order waiters are served in, including a holder that releases and claims again;
- a holder calling `claim()` again;
- releases by a non-holder;
- heartbeats, and the lease boundary (exactly `lease` is still valid, 1 ms more expires it);
- a faulted holder: the lift is handed on, the new holder's lease starts at the grant, and a stale release raises the fault and doesn't free the lift;
- a fault log that calls back into the arbiter while a fault is raised, to check it doesn't deadlock;
- four `Stacker` threads running 800 transfers in total.

## Decisions the ticket doesn't settle
1. **Calling `claim()` while already holding the lift doesn't restart the lease.** Only a heartbeat or a new grant does.
2. **Each stale release raises the fault again.** If an expired stacker calls `release()` several times before its next `claim()`, every call raises `LIFT_STALE_RELEASE`. It isn't one-shot.
3. **A stale release where expiry isn't the cause raises nothing.** For example, a stacker that never held the lift, or releases twice, just gets `false`.
4. **A stacker can be granted the lift and lose it before its thread runs.** If the lease expires between the grant and the thread waking, `claim()` still returns. That stacker then counts as expired, so its `release()` returns `false` and raises the stale fault.
5. **`waiting()` stops counting a stacker as soon as it's granted the lift**, even if its thread hasn't returned from `claim()` yet. At that point it is the holder.
6. **Two threads claiming with the same `StackerId` at once** are queued as separate waiters. I didn't treat that as an error.
7. **`poll()` uses the time from one clock reading** both to check expiry and to start the next holder's lease.