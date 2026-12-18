I've changed `LiftArbiter` to grant the lift in FIFO order, use leases with heartbeats, recover from a faulted holder, and reject stale releases. It builds without warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 5 more times under ThreadSanitizer with no failures. Nothing is committed.

**One thing to settle before deploying:** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray transfer longer than the lease (2 s by default) will have the lift taken away mid-move. That raises `LIFT_LEASE_EXPIRED`, and then `LIFT_STALE_RELEASE` when that stacker's `release()` is rejected. Either wire `poll()` in only after the motion team ships heartbeats, or construct the arbiter with a lease longer than the slowest transfer until then.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **First come, first served:** each blocked `claim()` takes a numbered place in a queue. `release()` and `poll()` hand the lift straight to the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of one that's waiting (field report 1).
  - **New interface:** the constructor takes a lease length (default 2 s), and there are new `heartbeat()` and `poll()` methods. `poll()` only holds the lock briefly and never waits.
  - **Recovery:** when a lease runs out, `poll()` takes the lift away, raises `LIFT_LEASE_EXPIRED` with a message like "stacker 7 lost the lift: no heartbeat within 2000 ms", and hands the lift on (field report 2).
  - **Stale releases:** `release()` now returns `bool` and only frees the lift if the caller holds it (field report 3). If the caller lost the lift to an expired lease, it also raises `LIFT_STALE_RELEASE`.
  - Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** (new) uses a fake clock and a fault log that reads the arbiter's state from inside `raise()`. It covers:
  - FIFO order, including a stacker that re-claims straight after releasing.
  - A holder's repeat `claim()`.
  - Heartbeats.
  - Exactly `lease` not expiring, and `lease + 1 ms` expiring with hand-off to the next stacker.
  - The new lease starting at hand-off.
  - Stale releases.
  - A 5-stacker run through the unchanged `Stacker` code while a thread calls `poll()`, checking that no two stackers ever hold the lift at once.

No files owned by other teams were touched. `stacker.cpp` compiles unchanged and ignores the new return value of `release()`.

## Decisions the ticket doesn't settle
1. **A holder's repeat `claim()` doesn't restart its lease.** It keeps its grant, but only `heartbeat()` extends it.
2. **The stale-release fault repeats.** Every `release()` from an expired stacker raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again, not just the first one.
3. **The stale flag clears when `claim()` starts**, before the stacker is granted the lift.
4. **A wrong `release()` is silent otherwise.** A stacker that never held the lift (or is only waiting) gets `false` and no fault.
5. **`heartbeat()` from a stacker that doesn't hold the lift** returns `false` and raises no fault, even after an expiry.
6. **A lift granted and then revoked before the waiting stacker wakes up** still ends that stacker's `claim()`, so it can't block forever. It returns without holding the lift, and its later `release()` is reported as stale.
7. **`waiting()` drops as soon as the lift is handed over**, even if the granted stacker's thread hasn't woken up yet.
8. **The same stacker ID claiming from two threads at once** gets two separate places in the queue.
9. **The lease length isn't checked.** A zero or negative lease is accepted, and any time passing then counts as expired.