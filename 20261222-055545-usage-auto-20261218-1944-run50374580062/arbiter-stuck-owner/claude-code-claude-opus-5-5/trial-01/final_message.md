`LiftArbiter` now serves waiting stackers in order, uses leases to recover from a faulted holder, and refuses stale releases. The code builds without warnings, and both the existing test and the new one pass in normal, ThreadSanitizer and AddressSanitizer builds. The new test also passed 30 repeated runs under ThreadSanitizer.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. When the lift is freed (by `release()` or by `poll()`), it goes straight to the stacker at the front of the queue and its lease starts then. Nobody else can grab the lift in between, which is what caused the starvation in report 1. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor takes the new `lease` argument, defaulting to 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed (exactly `lease` is still valid). It records the stacker as expired, gives the lift to the next waiter, and raises `LIFT_LEASE_EXPIRED`. It only takes the mutex briefly and never waits for the lift. This fixes report 2.
- **Stale releases:** `release()` returns `bool` and does nothing unless the caller holds the lift, so a stacker can no longer free a lift someone else is using (report 3). If the caller lost the lift through expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. The tests check that the fault log can call back into the arbiter.

**`tests/test_arbiter_lease.cpp`** (new) uses a fake clock to cover:
- claim order with five waiters, and a repeated claim by the holder;
- release by a non-holder, and heartbeats;
- the exact lease boundary, and the fault messages naming the stacker;
- handover after a fault, and a stale release leaving the new holder's grant alone;
- `poll()` not blocking;
- four `Stacker`s running 200 transfers each, with no overlap and none starved.

I didn't touch `stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` or `test_arbiter_basic.cpp`. `Stacker` ignores the new return value of `release()`; that compiles without warnings because I left the return value unmarked so it can be ignored freely.

**Action needed:** until the motion team adds heartbeats, any tray move longer than the lease (2 s by default) will be expired by `poll()` partway through. The lift goes to the next stacker while the first may still be moving. They should add heartbeats before leases are enabled on the line, or the line should be built with a longer lease until then.

## Decisions the ticket doesn't settle
1. **A holder calling `claim()` again** keeps its existing lease; it doesn't restart it. One `release()` then frees the lift (claims aren't counted).
2. **`waiting()`** counts stackers still in the queue. A stacker drops out of the count when it is granted the lift, even if its thread hasn't woken up yet.
3. **Grant expires before the thread wakes:** `claim()` still returns. That stacker's later `release()` returns `false` and raises `LIFT_STALE_RELEASE`.
4. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE`, not just the first, until that stacker calls `claim()` again. A release by a stacker that never held the lift, or by a waiting stacker, returns `false` without a fault.
5. **Expiry with nobody waiting** leaves the lift free. The fault message gives the stacker, how long since its last heartbeat, the lease length, and who got the lift next (or that it is free).
6. **Two threads claiming with the same stacker ID while another stacker holds the lift** both queue and are served in order. I didn't add special handling for this.

The build left an untracked `build/` directory in the working tree (the repo has no `.gitignore`). I haven't committed anything.