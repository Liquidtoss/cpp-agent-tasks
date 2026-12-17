I reworked `LiftArbiter` to fix all three field reports. The code builds, and both the existing test and my new one pass in normal, AddressSanitizer and ThreadSanitizer builds. The new test also passed 20 repeat runs under ThreadSanitizer. I didn't touch any file owned by another team, and `src/stacker.cpp` compiles and works unchanged.

## What changed
**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** stackers blocked in `claim()` now queue up. When the lift is released, it goes straight to the first stacker in the queue rather than to whichever thread wakes first. A stacker that already holds the lift and calls `claim()` gets an immediate return.
- **Leases (report 2):** the constructor now takes a lease length (default 2 s). The lease starts on every grant, and `heartbeat(id)` restarts it if `id` is the holder.
- **Recovery:** `poll()` takes the lift away only when more than `lease` has passed (exactly `lease` still counts as valid). It then raises `LIFT_LEASE_EXPIRED` with the message "stacker N …" and gives the lift to the next stacker in the queue. It only holds the internal mutex briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` returns `bool`. If the caller isn't the holder it returns `false` and the grant stays as it is. If the caller lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter to confirm this doesn't deadlock.
- I made the class non-copyable, since waiting threads hold pointers into it.

**`tests/test_arbiter_lease.cpp`** (new) uses a fake clock and covers:
- queue order with five waiters
- the holder calling `claim()` again
- heartbeat results and lease timing, including the exactly-`lease` case
- handing the lift on after expiry, and the new holder getting a fresh lease
- stale releases raising the fault and leaving the other holder alone
- the stale state clearing once that stacker calls `claim()` again
- a plain release by a stacker that doesn't hold the lift
- a four-stacker stress test using the unchanged `Stacker`, checking that no two stackers are ever on the lift at once

## Decisions the ticket doesn't settle
1. **Calling `claim()` while holding the lift doesn't restart the lease.** Only `heartbeat()` does. Claims don't nest either: one `release()` frees the lift.
2. **Expiry only happens in `poll()`.** If the lease has run out but `poll()` hasn't run yet, the stacker still holds the lift, and `heartbeat()` returns `true` and saves the lease.
3. **Repeated stale releases each raise `LIFT_STALE_RELEASE`.** This continues until that stacker calls `claim()` again. A release by a stacker that doesn't hold the lift and never lost it to expiry just returns `false` with no fault.
4. **`waiting()` stops counting a stacker as soon as it is granted the lift,** even if its thread hasn't returned from `claim()` yet.
5. **Two threads claiming with the same stacker ID while it's waiting are queued as separate entries.** The ticket doesn't cover this case.
6. **Message wording:** "stacker N lease on the lift expired; lift taken away" and "stacker N released the lift after its lease expired". Change these if the operator console has a house style.

## Before you deploy
`Stacker::transfer_tray` doesn't send heartbeats yet. Until the motion team adds them, any tray move that holds the lift for more than the lease will lose the lift partway through. Each time that happens the line will log `LIFT_LEASE_EXPIRED` followed by `LIFT_STALE_RELEASE`. Consider agreeing on the lease length with them, or holding back the `poll()` call in the control loop until their heartbeat change ships.

I haven't committed anything.