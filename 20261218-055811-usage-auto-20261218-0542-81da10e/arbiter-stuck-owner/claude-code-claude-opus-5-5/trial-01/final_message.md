I've rewritten `LiftArbiter` to cover all three field reports. It builds cleanly with no warnings, and both the existing test and my new test pass in the normal, ThreadSanitizer and AddressSanitizer builds. Nothing is committed, and I didn't touch any file `CONTRIBUTING.md` assigns to another team.

**One thing to sort out before rollout:** `src/stacker.cpp` doesn't send heartbeats yet. Once the control loop starts calling `poll()`, any tray move that takes longer than the lease (2 s by default) will lose the lift and raise `LIFT_LEASE_EXPIRED`. The stacker's own `release()` then raises `LIFT_STALE_RELEASE`. Either the motion team adds heartbeats first, or the line is set up with a lease longer than the slowest move.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **First come, first served (report 1):** waiting stackers sit in a queue in the order their `claim()` started. When the lift is released or a lease expires, the lift goes straight to the next stacker in the queue, so a newly arriving stacker can't jump ahead. A `claim()` by the current holder returns immediately.
- **Leases and recovery (report 2):** the constructor takes the new `lease` argument (default 2 s), and there's a new `heartbeat()`. The new `poll()` takes the lift back only when more than `lease` has passed (exactly `lease` is still valid). It raises `LIFT_LEASE_EXPIRED` naming the stacker and passes the lift to the next waiter. It only takes the internal lock briefly, so it never waits for the lift.
- **Stale releases (report 3):** `release()` returns `bool` and does nothing unless the caller holds the lift. A stacker that lost the lift through expiry raises `LIFT_STALE_RELEASE` on release until it calls `claim()` again.
- Faults are always raised after the lock is let go, as `CONTRIBUTING.md` requires. The test checks this by reading the arbiter's state from inside `raise()`.
- `src/stacker.cpp` compiles and works unchanged; it ignores the new `bool` from `release()`.

**New test:** `tests/test_arbiter_lease.cpp` covers:
- serving order with four waiters
- a re-claim by the holder
- heartbeats
- expiry at exactly `lease` versus 1 ms past it, and handing the lift to a waiter
- stale and wrong-stacker releases
- a concurrent run of four `Stacker`s with a polling thread, checking two stackers never hold the lift at once
- rejection of a negative lease

**Decisions the ticket doesn't settle**
1. **A re-claim by the holder doesn't restart the lease.** Only `heartbeat()` does, so a stacker can't keep the lift just by calling `claim()` repeatedly.
2. **When does a stacker stop counting as waiting?** `waiting()` drops as soon as the lift is handed to a stacker, even if its thread hasn't woken up yet.
3. **`LIFT_STALE_RELEASE` repeats.** It's raised on every stale release until the stacker calls `claim()` again (or starts waiting in it), not just the first time.
4. **Other wrong releases are silent.** A wrong-stacker release by a stacker whose lease never expired, or a second release, returns `false` without raising a fault. Report 3 suggests these might deserve their own fault code; tell me if you want one.
5. **Lease limits:** a negative lease throws `std::invalid_argument`. A lease of 0 is allowed and means the lift expires as soon as any time passes.
6. **Fault messages:** `LIFT_LEASE_EXPIRED` reads "stacker N lost the lift: no heartbeat within X ms". `LIFT_STALE_RELEASE` reads "stacker N released the lift after its lease expired".
7. **Same ID from two threads:** if two threads wait in `claim()` with the same stacker ID, each takes its own place in the queue. The second one isn't let through just because the first got the lift. Stackers shouldn't do this.
8. **Destroying the arbiter while stackers are still waiting in `claim()`** isn't handled, same as before.
9. **Copying:** I made `LiftArbiter` non-copyable, since waiting threads keep pointers into its queue. It already couldn't be copied because it holds a mutex.