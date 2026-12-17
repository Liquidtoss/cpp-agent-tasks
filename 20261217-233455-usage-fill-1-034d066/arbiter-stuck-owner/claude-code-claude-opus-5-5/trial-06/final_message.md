I've changed `LiftArbiter` so that waiting stackers get the lift in arrival order, a stacker that stops sending heartbeats loses it, and a late `release()` can no longer take the lift from the current holder. The code builds, and the existing test plus a new test file pass in the normal, ASan/UBSan and TSan builds. The new test also passed 50 repeated runs under TSan. I haven't committed anything.

## What changed

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**

- **First come, first served (report 1):** stackers blocked in `claim()` now wait in a queue in the order their calls started. When the lift is released, it goes straight to the stacker at the front, so a stacker that releases and immediately claims again lines up behind the others. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor takes an optional lease length (default 2 s), so existing code that builds a `LiftArbiter` still compiles. A lease starts whenever the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift (returns `false` otherwise).
- **Recovery (report 2):** `poll()` only takes the arbiter's own lock briefly and never waits for the lift. If more than the lease has passed (exactly the lease is still valid), it takes the lift away, hands it to the next waiting stacker, and raises `LIFT_LEASE_EXPIRED`. The message names the stacker that lost the lift and who got it, or says the lift is free.
- **Stale releases (report 3):** `release()` now returns `bool` and does nothing unless the caller holds the lift. If the caller lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- As `CONTRIBUTING.md` requires, faults are raised only after the lock is released. A test checks that the fault log can call back into `holder()` and `waiting()` without deadlocking.

**`tests/test_arbiter_lease.cpp`** (new) covers:
- arrival order with four waiters, and the report-1 pattern where a busy stacker re-claims;
- a holder claiming again;
- release and heartbeat from a stacker that doesn't hold the lift;
- the lease boundary (exactly the lease is valid, 1 ms more expires) and heartbeats restarting it;
- an expired lift going to the next waiter, whose lease starts at the grant;
- the stale-release fault, and no fault once that stacker has claimed again;
- four unchanged `Stacker`s running alongside a `poll()` thread, checking that only one is ever on the lift.

I didn't touch `stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` or `test_arbiter_basic.cpp`.

## Decisions the ticket doesn't settle

1. **Claiming again doesn't extend the lease.** Only `heartbeat()` restarts it; a `claim()` by the holder just returns.
2. **Stale-release faults can repeat.** A stacker stays marked as stale until its next `claim()`, so every stale `release()` before then raises `LIFT_STALE_RELEASE`, not just the first.
3. **A `release()` that was never valid raises no fault.** For example, releasing when you never held the lift, or while still waiting in the queue, just returns `false`.
4. **One expiry per `poll()`.** A newly granted stacker always starts a fresh lease, so at most one expiry can happen per call anyway.
5. **No `[[nodiscard]]` on `release()`.** `stacker.cpp` ignores the return value, and the attribute would cause warnings in the motion team's code.
6. **Two threads using the same stacker ID at once are just queued separately.** Only one controller per stacker is expected, so I didn't add special handling.
7. **Destroying the arbiter while stackers are still waiting isn't handled,** the same as before.

## Something to coordinate

Until the motion team adds heartbeats, any `transfer_tray` whose move takes longer than the lease (2 s by default) will lose the lift partway through. The next stacker will then get the lift while the first one is still moving its tray, and a `LIFT_LEASE_EXPIRED` fault will be raised. `poll()` is the only thing that triggers expiry, so this can't happen until the control loop starts calling `poll()`. That loop shouldn't start calling it until heartbeats ship, or the lease should be set longer than the longest move for now.