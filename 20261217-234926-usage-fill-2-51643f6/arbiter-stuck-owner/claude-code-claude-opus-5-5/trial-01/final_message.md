I've reworked `LiftArbiter` to fix all three field reports. It builds, and both the existing test and my new one pass in a normal build, an AddressSanitizer/UBSan build and a ThreadSanitizer build. I didn't edit any file another team owns: `stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` and `test_arbiter_basic.cpp` are unchanged. Nothing is committed.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` takes a ticket and joins a queue. When the lift is freed, it is handed straight to the stacker at the front of the queue, so another stacker can't grab it before that one wakes up. `waiting()` is the queue length. A `claim()` from the stacker that already holds the lift returns at once.
- **Leases and recovery (report 2):** the constructor now takes a lease length (default 2 s). `heartbeat(id)` restarts the lease. `poll()` takes the lift away once more than the lease has passed since the grant or last heartbeat (exactly the lease length still counts as valid). It then raises `LIFT_LEASE_EXPIRED` with the stacker's id in the message and passes the lift to the next waiting stacker. `poll()` only holds the internal lock briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` now returns `bool`, and a stacker that doesn't hold the lift can't free it or change who has it. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are only raised after the lock is released, as `CONTRIBUTING.md` requires. The tests check this with a fault log that calls back into the arbiter.
- `Stacker` compiles and works unchanged; it just ignores the new return value of `release()`.

**`tests/test_arbiter_lease.cpp` (new)** uses a hand-driven clock and covers:
- grant order with five waiting stackers;
- a repeat `claim()` by the holder;
- heartbeat results, and the boundary at exactly the lease length versus one nanosecond past it;
- recovery after a stacker faults, with the lift passing to the next waiter and their lease starting at hand-over;
- stale releases raising the fault and leaving the grant alone, and a new `claim()` clearing that state;
- a stress run of four unmodified `Stacker`s doing 800 transfers.

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does. So a stacker controller that resets and calls `claim()` again before its lease runs out just keeps the old grant and its remaining lease time.
2. **The stale-release flag stays until that stacker's next `claim()`.** Each stale release before then raises `LIFT_STALE_RELEASE` again, not just the first. A wrong release from a stacker whose lease never expired just returns `false` with no fault.
3. **A negative lease throws `std::invalid_argument`.** A zero lease is allowed: the lift then expires at the first `poll()` after any time has passed.
4. **The waiting queue is per call, not per stacker.** If two threads call `claim()` with the same id, each gets its own place in the queue.
5. **Rollout risk:** the motion team's `Stacker` doesn't send heartbeats yet, so any tray move that takes longer than 2 s will now lose the lift, with a `LIFT_LEASE_EXPIRED` fault. Until their heartbeat change lands, the machine should either use a longer lease or start calling `poll()` only once that change is in.
6. Destroying the arbiter while stackers are still blocked in `claim()` is still not handled, as before.