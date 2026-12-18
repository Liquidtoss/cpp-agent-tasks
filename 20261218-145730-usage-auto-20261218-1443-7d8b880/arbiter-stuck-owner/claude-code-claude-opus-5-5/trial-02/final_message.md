I've changed `LiftArbiter` to do everything the ticket asks. It builds without warnings, and both the existing test and my new test file pass in the normal build and under the address and thread sanitizers. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_lease.cpp`. None of the files that `CONTRIBUTING.md` assigns to other teams were touched, and `src/stacker.cpp` compiles and works unchanged.

**Changes**
- **First come, first served:** each `claim()` takes a numbered ticket and joins a queue. When the lift is released or a lease expires, it goes straight to the front of the queue, so nobody can jump ahead. A `claim()` from the current holder returns immediately. `waiting()` returns the queue length.
- **Leases:** the constructor takes a lease length (default 2 s). The lease starts when the lift is granted. If the lift is handed over from the queue, the new holder's lease starts at the handover, not when its thread wakes up. `heartbeat(id)` restarts the lease and returns `true` only for the holder.
- **`poll()`:** if more than the lease has passed (exactly the lease is still fine), it takes the lift away, gives it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with a message such as "stacker 1 lease on the lift expired; lift taken away". It only holds the internal lock briefly and never waits for the lift.
- **`release()` returns `bool`:** it returns `false` for any stacker that doesn't hold the lift and leaves the grant alone. This fixes field report 3. If that stacker lost the lift to an expired lease and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** both are raised after the lock is released. The tests use a fault log that calls `holder()` and `waiting()` from inside `raise()` to check this doesn't deadlock.
- **Tests:** the new tests cover:
  - the order waiting stackers are served in;
  - a second `claim()` by the holder;
  - `release()` by a stacker that isn't the holder;
  - heartbeats and the exactly-the-lease boundary;
  - a faulted holder expiring and the lift passing to the next stacker;
  - stale releases;
  - `poll()` not blocking;
  - a stress run of 4 stackers × 200 transfers that checks two stackers are never on the lift at once.

**Decision for the motion team before `poll()` goes live:** `Stacker` doesn't send heartbeats yet. Once the control loop calls `poll()`, any transfer longer than the lease (2 s by default) will lose the lift partway through. Another stacker then gets it, and the original stacker's `release()` raises `LIFT_STALE_RELEASE`. The code still compiles and the existing behaviour is unchanged until `poll()` is called. Until the motion team adds heartbeats, either hold off calling `poll()` or pass a lease longer than the slowest tray move.

**Other decisions the ticket doesn't settle**
1. A second `claim()` by the holder doesn't restart the lease; only `heartbeat()` does. It also doesn't stack, so one `release()` frees the lift.
2. `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again, not just the first time. A second release from a stacker that released normally returns `false` without a fault.
3. If the lift passes to a waiting stacker and its lease also expires before its thread wakes up, its `claim()` still returns rather than hanging. That stacker then counts as having lost the lift by expiry, so its `release()` raises `LIFT_STALE_RELEASE`.
4. If a stacker's lease expired and it has already called `claim()` again and is waiting, its earlier `release()` isn't treated as stale. It just returns `false`, because the new `claim()` cleared the stale status.
5. The stress test uses the real clock. That's allowed because the no-real-clock rule only covers lift code, and the 10 s lease means `poll()` never fires during the test.