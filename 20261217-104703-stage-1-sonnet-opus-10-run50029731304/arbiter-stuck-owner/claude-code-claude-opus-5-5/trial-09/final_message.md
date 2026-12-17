I've changed `LiftArbiter` to fix all three reported problems. Stackers now get the lift first come, first served. A stacker that stops sending heartbeats loses the lift. A release from a stacker that doesn't hold the lift no longer frees it. The code builds and both the existing test and the new test pass, in a normal build and under the address and thread sanitizers (the thread-sanitizer run repeated 20 times). I only touched the files we own and haven't committed anything.

**Changes**
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`:**
  - **Queue:** stackers waiting in `claim()` now sit in a first-in, first-out queue, each with a number taken when its `claim()` starts. On `release()` or lease expiry the lift goes straight to the front of the queue, so another stacker can't jump in at that moment. That's what caused the starvation in report 1.
  - **Repeat claim:** `claim()` by the current holder returns immediately and keeps its grant.
  - **New constructor argument:** a `lease` length, 2 s by default. Existing two-argument calls still compile.
  - **`heartbeat(id)`:** restarts the lease and returns `true` only for the holder.
  - **`poll()`:** never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, hands it to the next waiting stacker or frees it, and then raises `LIFT_LEASE_EXPIRED` naming the stacker. The fault is raised only after the lock is dropped, as `CONTRIBUTING.md` requires.
  - **`release(id)`:** now returns `bool`. When the caller isn't the holder it returns `false` and leaves the grant alone, which fixes report 3. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift through expiry and hasn't called `claim()` since.
  - **`waiting()`:** now returns the queue length.
- **`tests/test_arbiter_lease.cpp` (new):**
  - **Ordering:** the lift goes out in `claim()` order, and a stacker that claims again goes behind ones already waiting.
  - **Claims and releases:** a holder's repeat `claim()` doesn't block, and releases or heartbeats from other stackers are rejected.
  - **Lease timing:** exactly `lease` is still valid and one millisecond more expires it. The fault message names the stacker, the lift passes to the next waiter, and a new holder's lease starts when it's granted.
  - **Stale releases:** the stale-release fault is raised and stops once that stacker claims again.
  - **Console callback:** a fault log that calls back into the arbiter, like the real console, doesn't deadlock.
  - **Unchanged motion code:** four `Stacker` threads run 800 transfers through `src/stacker.cpp` as it is.

**Decisions the ticket doesn't settle**
1. **Repeat claim doesn't renew the lease.** A holder's repeat `claim()` keeps the original lease start, so only `heartbeat()` extends it.
2. **Which releases count as stale.** Only a stacker that lost the lift through expiry and hasn't claimed since triggers `LIFT_STALE_RELEASE`. Every later release from it raises the fault again until it calls `claim()`. Other wrong releases (never held it, or released twice) just return `false` with no fault.
3. **Expiry with nobody waiting** frees the lift.
4. **When `waiting()` drops.** A stacker stops counting in `waiting()` once it is granted the lift, even if its thread hasn't returned from `claim()` yet. Its lease starts at that grant.
5. **Lease length isn't validated.** A zero lease makes the holder expire on the next `poll()` unless a heartbeat arrives in the same millisecond.
6. **Two threads with the same stacker ID** aren't handled specially: the second is treated as the holder.

**For the motion team:** with `src/stacker.cpp` unchanged, any tray move longer than the 2 s lease will now be expired by `poll()`. When that happens, the lift goes to the next stacker mid-move, `release()` returns `false` and `LIFT_STALE_RELEASE` is raised. The arbiter stays consistent, but the motion team needs to add heartbeats, or the constructor needs a longer lease, before this goes on the line.