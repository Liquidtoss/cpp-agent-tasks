I've made all the LIFT-214 changes. The code builds without warnings, and both the existing test and the new one pass in the normal, ThreadSanitizer and AddressSanitizer builds. I only edited `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one test file. No file owned by another team was touched, and nothing is committed yet.

## What changed

- **First come, first served:** waiting stackers are kept in a queue in the order their `claim()` started. When the lift is released or a lease expires, it goes straight to the front of the queue. Under the old code, whichever thread woke up first got the lift, which is how one stacker could be starved. A `claim()` by the current holder returns immediately.
- **Leases:** the constructor now takes `lease`, defaulting to 2 s. The lease starts at the moment of the grant, including when the lift is handed to a waiting stacker, not when that stacker's thread wakes up. `heartbeat(id)` restarts the lease only for the holder.
- **Recovery:** `poll()` holds the lock only briefly and never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, hands it to the next waiting stacker, and raises `LIFT_LEASE_EXPIRED` with a message like "stacker 1 lost the lift…". This fixes the hang in report 2.
- **Stale releases:** `release()` returns `bool` and only takes effect for the holder, which fixes report 3. A stacker whose lease expired and who hasn't called `claim()` since also triggers `LIFT_STALE_RELEASE`.
- **Faults** are always raised after the lock is released, as `CONTRIBUTING.md` requires. The test's fault log calls back into the arbiter to prove this doesn't deadlock.
- **`waiting()`** now returns the length of the queue.
- **`src/stacker.cpp`** compiles and works unchanged; it simply ignores the new `bool` from `release()`.
- **Tests (`tests/test_arbiter_lease.cpp`):**
  - Waiters get the lift in claim order, and a third stacker isn't starved by two others taking turns.
  - A holder can call `claim()` again without blocking.
  - Heartbeats return the right value and keep the lift.
  - A lease of exactly `lease` is still valid; 1 ms more expires it, and the lift goes to the next waiter.
  - Stale releases raise the fault only when they should.
  - The field scenario: a faulted holder is recovered and real `Stacker`s carry on.
  - A 6-thread stress test checks that two stackers never hold the lift at once.

## Decisions the ticket doesn't settle

1. **Calling `claim()` again while holding the lift doesn't restart the lease.** Only `heartbeat()` does, so a stacker can't keep the lift just by calling `claim()` repeatedly.
2. **Overdue leases:** if the lease has run out but `poll()` hasn't run yet, the stacker still holds the lift. So `heartbeat()` returns `true` and renews it, and `release()` succeeds. Expiry only happens in `poll()`.
3. **Which releases count as stale:** a stacker stays marked as "expired" until its next `claim()`, so every release before then raises `LIFT_STALE_RELEASE`, not just the first. A wrong release by a stacker that never lost its lease returns `false` without a fault. That includes a stacker that is still waiting in `claim()`.
4. **No `[[nodiscard]]` on `release()`.** Adding it would cause warnings in the motion team's code, which ignores the return value.
5. **Short race:** if a waiting stacker is granted the lift and its lease expires before its thread wakes (only realistic with a tiny lease or a test clock), its `claim()` still returns. Its later `release()` then returns `false` and is reported as stale.
6. **Fault message wording** is my choice; it includes the stacker id and the lease length.

**Risk to check with the motion team:** `Stacker::transfer_tray` doesn't send heartbeats yet. Once the control loop starts calling `poll()`, any transfer longer than the lease (2 s by default) will have the lift taken away and raise `LIFT_LEASE_EXPIRED`. That transfer's own `release()` will then raise `LIFT_STALE_RELEASE`. Until they add heartbeats, either set the lease above the longest transfer or hold off on calling `poll()`.