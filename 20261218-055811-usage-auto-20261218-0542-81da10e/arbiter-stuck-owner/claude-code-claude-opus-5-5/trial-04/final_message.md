`LiftArbiter` now serves stackers in the order they asked, has leases with recovery, and rejects releases from stackers that don't hold the lift. It builds, and both the existing test and my new tests pass. They also pass under ThreadSanitizer and Address/UB sanitizer builds. I changed only `include/lift/arbiter.hpp` and `src/arbiter.cpp`, plus one new test file. `stacker.cpp` and the other files owned by other teams are untouched.

**One thing to deal with before this ships:** `stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any transfer longer than the lease (2 s by default) loses the lift partway through the move. That raises `LIFT_LEASE_EXPIRED`, and then `LIFT_STALE_RELEASE` when the stacker finishes. Short transfers work as before. The code compiles and runs unchanged, but please confirm with the motion team that moves fit within 2 s, or roll this out together with their heartbeat change or a longer lease.

**Changes**
- **First come, first served (report 1):** each waiting `claim()` takes a numbered ticket and joins a queue. The lift goes straight to the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of someone already waiting. A `claim()` by the current holder returns at once.
- **Leases:** the constructor takes the lease length, defaulting to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` is the holder.
- **Recovery (report 2):** if more than `lease` has passed, `poll()` takes the lift away, wakes the next waiter, then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. It holds the internal lock only briefly and never waits for the lift. Exactly `lease` still counts as valid.
- **Stale releases (report 3):** `release()` returns `bool` and does nothing unless the caller holds the lift. A stacker that lost the lift through expiry and hasn't called `claim()` since also triggers `LIFT_STALE_RELEASE`.
- **Faults:** both are raised after the lock is released, as `CONTRIBUTING.md` requires. The tests check this with a fault log that calls back into the arbiter.
- **Tests:** `tests/test_arbiter_lease.cpp` uses a fake clock to cover:
  - serving order, including a releasing stacker trying to get back in first
  - repeat claims by the holder
  - the exact lease boundary and heartbeats
  - expiry handing over to the next waiter, with fault codes and stacker names in the messages
  - stale and wrong-stacker releases
  - a four-stacker stress run through the unchanged `Stacker` code

**Decisions the ticket doesn't settle**
1. **A holder's repeat `claim()` doesn't restart its lease.** Only a grant or `heartbeat()` does.
2. **Wrong-stacker releases:** a release by a stacker that never held the lift, or a second release, just returns `false` with no fault. Only releases after an expiry raise a fault.
3. **Repeated stale releases each raise a fault** until that stacker calls `claim()` again.
4. **The stale flag clears when `claim()` is called,** even if that claim is still waiting in the queue.
5. **Expiry with nobody waiting leaves the lift free.**
6. **A waiter whose own lease runs out before its thread wakes** still returns from `claim()`. It won't hold the lift, and its later `release()` returns `false` with a stale-release fault. This only happens if a lease is shorter than thread wake-up time.
7. **Fault message wording:**
   - "stacker N lost the lift: lease expired without a heartbeat"
   - "stacker N released the lift after its lease expired"
8. **No upper limit on waiting:** `claim()` still waits indefinitely; it is never cancelled or timed out.

I didn't add a `.gitignore`, so `build/` shows up as untracked.