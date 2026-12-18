`LiftArbiter` now serves claims in order, expires leases through `poll()`, and rejects stale releases. The build is clean, and both test executables pass in a plain build and under the ThreadSanitizer and AddressSanitizer/UBSan builds. I didn't touch `src/stacker.cpp`, the stacker header or the other teams' files.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`):
- **First come, first served:** blocked `claim()` calls wait in a queue and get the lift in the order their calls started. When the lift is released or taken away, it goes straight to the next waiter, so a newly arriving `claim()` can't jump ahead. A `claim()` by the current holder returns immediately and leaves its grant alone.
- **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` returns `true` and restarts the lease only for the holder. A lease starts when the lift is granted.
- **`poll()`:** it takes the lift away once more than `lease` has passed since the grant or last heartbeat. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. `FaultLog::raise()` is always called after the lock is released, as `CONTRIBUTING.md` requires.
- **`release()`:** it now returns `bool`. A non-holder gets `false` and the grant stays unchanged, which fixes the case where a stale release freed the lift under another stacker. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **`waiting()`:** it counts only the stackers blocked in `claim()`.

**Tests:** `tests/test_arbiter_lease.cpp` is new and uses a fake clock. It covers:
- FIFO order and holder re-claim.
- The exact-`lease` boundary and `heartbeat`.
- Expiry and handoff to a waiter, with the fault message naming the stacker.
- A fresh lease for the new holder.
- Stale and unknown releases.
- Recovery after a re-claim.

**Decisions the ticket doesn't settle:**
- Until `poll()` runs, a holder whose lease has run out keeps the lift. A late `heartbeat()` or `release()` before the next `poll()` still succeeds.
- A repeat `claim()` by the holder doesn't restart its lease.
- After `LIFT_STALE_RELEASE`, the stacker stays flagged as stale. Each further `release()` before its next `claim()` raises the fault again.
- `release()` by a stacker that never held the lift returns `false` and raises no fault.
- If the holder's lease expires and nobody is waiting, the lift is freed and the fault is still raised.
- Stackers don't send heartbeats yet, so with the real `Stacker`, any `transfer_tray` longer than 2 s will lose the lift once `poll()` runs. The motion team should add heartbeats first, or the deployment should pass a longer lease.