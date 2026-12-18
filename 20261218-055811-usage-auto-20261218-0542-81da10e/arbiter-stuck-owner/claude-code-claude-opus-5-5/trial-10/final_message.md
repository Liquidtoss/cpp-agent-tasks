`LiftArbiter` now serves stackers in the order they called `claim()`, uses leases with `heartbeat()` and `poll()` for recovery, and reports stale releases. It builds without warnings, and both tests (the existing one and my new one) pass in normal, AddressSanitizer and ThreadSanitizer builds. I ran the new test 10 times in each build with no failures. I didn't touch `stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` or `test_arbiter_basic.cpp`, and nothing is committed.

## Changes
- **`include/lift/arbiter.hpp`**: added the lease argument to the constructor (default 2 s), `bool release()`, `bool heartbeat()` and `void poll()`, with comments describing the new behaviour.
- **`src/arbiter.cpp`**:
  - **Ordering (report 1):** each `claim()` takes a numbered place in a queue. Whenever the lift is released or a lease expires, it goes straight to the stacker at the front, so a stacker that releases and claims again goes to the back.
  - **Leases (report 2):** the lease starts when the lift is granted, and `heartbeat()` restarts it. `poll()` takes the lift away only when *more* than `lease` has passed, then grants it to the next stacker. `poll()` only takes the lock briefly and never waits for the lift.
  - **Releases (report 3):** `release()` frees the lift only if the caller holds it. A stacker that lost the lift through expiry is remembered until its next `claim()`.
  - **Faults:** both fault messages name the stacker (e.g. "stacker 1 lost the lift…"). Following `CONTRIBUTING.md`, they are raised only after the lock is released.
- **`tests/test_arbiter_lease.cpp`** (new) covers:
  - claim order with four waiters;
  - the field starvation case (a holder releasing and claiming again goes behind the waiters);
  - a holder claiming again;
  - the exact lease boundary, and heartbeats from the holder and non-holders;
  - handing over to the next stacker after expiry, with a fresh lease;
  - stale and non-stale releases;
  - the unchanged `Stacker` with three threads.

  Its fault log calls back into the arbiter on every fault, so raising a fault under the lock would make the test hang.

## Decisions the ticket doesn't settle
1. **Existing stackers will lose the lift during long moves.** `Stacker::transfer_tray` doesn't send heartbeats yet, so any move longer than 2 s gets its lease taken away. The stacker's `release()` then returns `false`, which `Stacker` ignores, and raises `LIFT_STALE_RELEASE`. Until the motion team adds heartbeats, consider building the arbiter with a longer lease. I didn't mark `release()` `[[nodiscard]]`, because that would make `stacker.cpp` produce warnings.
2. **Claiming the lift you already hold doesn't restart the lease.** It just keeps the grant; only `heartbeat()` extends it.
3. **Every stale release raises a fault.** Repeated `release()` calls after expiry each raise `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. A wrong release by a stacker that never had its lease expire returns `false` with no fault.
4. **A stacker stops being "stale" as soon as its `claim()` starts**, not when it gets the lift. So a `release()` while it is still waiting returns `false` without a fault.
5. **`claim()` can return with the lift already gone.** If the lease expires before the granted thread wakes up, `claim()` still returns. That stacker's later `release()` is then treated as stale.
6. **`waiting()` stops counting a stacker as soon as it is granted the lift**, even if its thread hasn't woken up yet.
7. **The lease length isn't checked.** A zero or negative lease is accepted as given.
8. **Same stacker ID on two threads.** If two threads claim with the same ID, each gets its own place in the queue.
9. **No-op `poll()`:** `poll()` with no holder, or with a lease still valid, does nothing.

I also replaced an early version of the starvation test that used real threads and timing. It failed sometimes because of OS scheduling, not the arbiter, so the final test pins the order of claims instead. The `build/` directory from the build is left untracked in the repo.