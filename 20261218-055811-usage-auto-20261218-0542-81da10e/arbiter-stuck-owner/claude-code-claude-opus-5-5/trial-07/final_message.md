I've reworked `LiftArbiter` to cover all three field reports. It builds with no warnings, and both test programs (the existing one and a new one) pass in the normal, AddressSanitizer and ThreadSanitizer builds. The new test also passed 10 repeat runs under ThreadSanitizer. I didn't touch any file another team owns, and `src/stacker.cpp` compiles and works unchanged. Nothing is committed; I deleted my local build directories afterwards.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** stackers blocked in `claim()` wait in a queue in the order they called it. When the lift is released or a lease expires, it goes straight to the stacker at the front, so a stacker that releases and immediately claims again can't jump ahead of one already waiting. If the holder calls `claim()` again, it returns at once.
- **Leases (report 2):** the constructor takes a `lease` (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it only for the holder.
- **`poll()`:** if more than `lease` has passed (exactly `lease` is still fine), it takes the lift away, raises `LIFT_LEASE_EXPIRED` ("Stacker N lost the lift: no heartbeat within the lease") and gives the lift to the next waiting stacker. It only holds the internal lock briefly and never waits for the lift.
- **`release()` returns `bool` (report 3):** a release by a stacker that doesn't hold the lift returns `false` and changes nothing. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires.

**`tests/test_arbiter_lease.cpp` (new)**
It uses a test clock you can move forward by hand, and a fault log that calls back into the arbiter from `raise()`. It covers:
- five waiting stackers getting the lift in the order they called `claim()`
- a stacker that claims again straight away not overtaking one already waiting
- a repeat `claim()` by the holder
- heartbeat results, and the lease limit (still valid at exactly `lease`, expired 1 ms later)
- the lift passing to the next stacker on expiry, with the fault raised after the handover
- stale and unrelated releases
- `claim()` clearing the stale state
- `poll()` when nobody is waiting
- four unmodified `Stacker`s doing 800 transfers with no overlap

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** "Keeps its grant" could be read either way; I kept `heartbeat()` as the only thing that renews a lease.
2. **`waiting()` counts stackers that haven't been granted the lift yet.** A stacker that has just been handed the lift, but whose thread hasn't woken up, no longer counts.
3. **The stale state lasts until that stacker's next `claim()`.** Until then, every release by it raises `LIFT_STALE_RELEASE`, not just the first one.
4. **A release by a stacker that is waiting in `claim()` or never held the lift** returns `false` with no fault.
5. **Expiry before wake-up:** if a waiting stacker is granted the lift and its lease expires before its thread wakes, its `claim()` still returns. Its later `release()` is then treated as stale. Nothing ever revokes an expiry.
6. **Not handled:** the same stacker ID calling `claim()` from two threads at once, a zero or negative lease, and destroying the arbiter while stackers are still waiting.
7. **No `[[nodiscard]]` on `release()`.** It would make `src/stacker.cpp` produce warnings.

**Heads-up for the motion team:** until they add heartbeats, any transfer that holds the lift longer than 2 s will be taken away once `poll()` runs. That raises `LIFT_LEASE_EXPIRED`, and the stacker's later release raises `LIFT_STALE_RELEASE`. They should add heartbeats before the control loop starts calling `poll()`, or the lease should be set longer than the slowest transfer.