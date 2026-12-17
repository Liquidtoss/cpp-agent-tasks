I've rewritten `LiftArbiter` to fix all three field reports: stackers now get the lift in arrival order, a faulted holder loses it when its lease runs out, and a stacker can no longer release a lift it doesn't hold. The project builds without warnings, and both test programs pass in the normal, ThreadSanitizer and AddressSanitizer builds. I haven't committed anything.

## Changes
**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. When the lift is freed (by `release()` or `poll()`), it goes straight to the stacker at the front of the queue, so a stacker that just released it can't jump back in ahead of the others (report 1). If the holder calls `claim()` again, it returns at once without changing anything.
- **Leases:** the constructor takes a `lease` argument (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift; otherwise it returns `false`.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` with a message like `stacker 3 lost the lift: no heartbeat within 2000 ms` and hands the lift to the next waiter (report 2). It only holds the lock briefly and never waits for the lift.
- **Stale releases:** `release()` returns `bool` and does nothing unless the caller holds the lift (report 3). It raises `LIFT_STALE_RELEASE` if the caller lost the lift through expiry and hasn't called `claim()` since.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. `src/stacker.cpp` compiles unchanged, because a call that ignores the return value still works now that `release()` returns `bool`.

**New `tests/test_arbiter_lease.cpp`** covers:
- the queue order and a repeated `claim()` by the holder;
- heartbeats, and expiry at exactly `lease` versus one millisecond past it;
- the fault codes and messages, with a fault log that calls back into the arbiter while raising, so a held lock would cause a deadlock;
- stale and non-holder releases, and `claim()` clearing the stale state;
- a waiter that is granted the lift and loses it before its thread wakes;
- three real `Stacker`s doing 600 transfers.

## Decisions the ticket doesn't settle
1. **The motion team's code has no heartbeats yet.** With `poll()` running and the 2 s default, any `transfer_tray` whose move takes more than 2 s will have the lift taken away mid-move. When it then calls `release()`, that raises `LIFT_STALE_RELEASE`. The lease should be set longer than the slowest move until they add heartbeats.
2. **`waiting()` counts stackers still in the queue.** A stacker drops out of the count as soon as it is granted the lift, even if its thread hasn't woken yet.
3. **A granted stacker may already have lost the lift when `claim()` returns.** If its lease expires before its thread wakes, `claim()` still returns rather than blocking forever. The stacker then finds out because `heartbeat()` and `release()` return `false`.
4. **A repeated stale release faults every time.** The stale state only clears when that stacker calls `claim()` again. A release from a stacker that never held the lift returns `false` and raises no fault.
5. **A stacker can join the queue while its own lease is running out.** If the holder calls `claim()` after losing the lift, it waits in line like any other stacker.