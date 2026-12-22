`LiftArbiter` now serves waiting stackers first come, first served, expires leases, and checks who is releasing. It builds cleanly, and the existing and new tests pass under both the address and thread sanitizers. I didn't commit anything.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **Order:** blocked claims go into a FIFO queue, and a release or an expiry hands the lift straight to the head of the queue. A new claimant can't jump ahead of the queue, which should fix the starvation. A `claim()` by the current holder returns immediately and keeps its grant.
  - **Leases:** the constructor takes a lease length, defaulting to 2 s. `heartbeat(id)` and `poll()` are added. A lease starts when the lift is granted, and a holder that is exactly `lease` old is still valid.
  - **Expiry:** `poll()` never blocks. On expiry it takes the lift away, raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and grants the lift to the next waiter.
  - **Stale releases:** `release()` returns `bool`. A release from anyone but the holder returns false and leaves the grant unchanged, which should fix the case where a stacker freed the lift while another was using it. If the caller lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
  - **Faults and locking:** faults are raised after the mutex is released, as `CONTRIBUTING.md` requires. `waiting()` returns the queue length.
- **`tests/test_arbiter_lease.cpp` (new):** covers FIFO order, re-claim by the holder, the exact-lease boundary, heartbeat, expiry and handover, both fault codes, stale and unknown releases, and the lease starting at grant time. The test uses a fake clock.
- **Other teams' files:** I didn't touch any file `CONTRIBUTING.md` assigns to another team. `src/stacker.cpp` compiles and works unchanged, because it ignores the new `bool` from `release()`. It sends no heartbeats yet, so any `move()` longer than the lease will lose the lift on the next `poll()`.

## Decisions the ticket doesn't settle
- A holder's repeat `claim()` doesn't restart its lease. Only `heartbeat()` does.
- If the lease has run out but `poll()` hasn't run yet, `heartbeat()` still returns true and saves the lift. Only `poll()` takes it away.
- A stacker marked as "lost the lift to expiry" stays marked until it calls `claim()` again. Repeated stale releases each raise `LIFT_STALE_RELEASE`. A release from a stacker that never held the lift returns false without a fault.
- If a stacker was marked as expired and then claims again, the mark is cleared as soon as the claim starts, even if it still has to wait.
- Two concurrent `claim()` calls with the same id (a duplicate) each get their own place in the queue. I didn't try to handle that case.
- A lift granted to a waiter during expiry or release gets a fresh lease starting at the moment it is granted, not at the moment of the claim.
- The fault messages say "stacker N lost the lift: lease expired without heartbeat" and "stacker N released the lift after its lease expired".