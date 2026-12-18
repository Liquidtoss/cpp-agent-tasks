I've reworked `LiftArbiter` so stackers get the lift in arrival order, a holder that stops sending heartbeats loses the lift, and a stacker can't release the lift while another one holds it. The build passes and both tests pass: the existing one and a new `tests/test_arbiter_lease.cpp`. I ran them 20 times each in the normal, ThreadSanitizer and AddressSanitizer builds, with no failures. I haven't committed anything.

**One risk before this ships.** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move that takes longer than the lease (2 s by default) will have the lift taken away and given to the next stacker while the move is still running. The motion team should add heartbeats before `poll()` is turned on, or the lease should be set longer than the slowest move.

**Changes**
- **`include/lift/arbiter.hpp`:** the new constructor with the lease length, `bool release()`, `heartbeat()` and `poll()`, as the ticket specifies. Each method's comment now describes its behaviour.
- **`src/arbiter.cpp`:**
  - Each `claim()` takes a numbered place in a queue. On release or lease expiry, the lift goes straight to the stacker at the front, so a stacker that releases and claims again right away can't jump ahead. This fixes reports 1 and 2.
  - `release()` checks that the caller holds the lift, which fixes report 3.
  - `poll()` never waits for the lift.
  - Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires. The test's fault log reads back from the arbiter while a fault is being raised, to prove this doesn't deadlock.
- **`tests/test_arbiter_lease.cpp`** (new, with a test-controlled clock) covers:
  - first-come-first-served order, including a stacker that releases and claims again right away;
  - a holder calling `claim()` again;
  - a heartbeat restarting the lease;
  - exactly `lease` still being valid while `lease` + 1 ms expires;
  - expiry passing the lift on and unblocking the waiters;
  - the new holder's lease starting when it gets the lift;
  - stale releases;
  - three `Stacker`s running concurrently.

I didn't edit any file that `CONTRIBUTING.md` assigns to another team.

**Decisions the ticket doesn't settle**
1. **A second `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does. Otherwise a stuck control loop calling `claim()` could keep the lift forever. It also doesn't stack: one `release()` frees the lift.
2. **The new holder's lease starts when it is given the lift,** which is when the previous holder releases or `poll()` expires it, not when its thread wakes up.
3. **`waiting()` stops counting a stacker as soon as it is given the lift,** even if its thread hasn't returned from `claim()` yet.
4. **`LIFT_STALE_RELEASE` is raised once per expiry.** A second stale release returns `false` without another fault. A release by a stacker that never held the lift also returns `false` without a fault.
5. **Fault messages:** "stacker N lost the lift: no heartbeat within the lease" and "stacker N released the lift after its lease expired".
6. **No validation of the lease length:** a lease of zero or less makes any holder expire at the next `poll()`.
7. **Same stacker number from two threads:** if two threads claim with the same number while neither holds the lift, both are queued and each is given the lift in turn.