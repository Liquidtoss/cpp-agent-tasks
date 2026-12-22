I changed `LiftArbiter` to hand the lift out first-come-first-served and to use leases, with `heartbeat()`, `poll()` and stale-release handling. The build is warning-free and both test executables pass in a plain build, an address/UB sanitizer build and a thread sanitizer build.

**What changed** (in `include/lift/arbiter.hpp` and `src/arbiter.cpp`)
- **FIFO:** blocked `claim()` calls wait in a queue and get the lift in the order they started. When the lift is released, or taken away by expiry, it goes straight to the first waiter. A stacker that claims while already holding the lift returns immediately and keeps its grant.
- **Leases:** the constructor takes a `lease` argument, defaulting to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it. `heartbeat()` returns `true` only for the current holder.
- **`poll()`:**
  - It takes the lift away only when more than `lease` has passed. Exactly `lease` is still valid.
  - On expiry it raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
  - All fault raises happen after the mutex is released, as `CONTRIBUTING.md` requires.
- **`release()`:**
  - It now returns `bool`. A real holder gets `true` and the lift passes to the next waiter.
  - A non-holder gets `false` and the grant is unchanged.
  - If the caller lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Other files:** `src/stacker.cpp` is untouched and still compiles. `holder()` and `waiting()` still work as documented.
- **Tests:** the new `tests/test_arbiter_lease.cpp` covers FIFO order, re-claim, the lease boundary, heartbeat, expiry handoff, both stale-release outcomes, and `poll()` on a free lift.

**Decisions the ticket doesn't settle**
- **Stacker without heartbeats:** `Stacker::transfer_tray` doesn't send heartbeats yet. Until the motion team adds them, any move longer than the lease (2 s by default) loses the lift on the next `poll()`.
- **Heartbeat after expiry:** a late heartbeat succeeds if `poll()` hasn't yet taken the lift. Expiry only happens inside `poll()`.
- **Repeated stale releases:** `LIFT_STALE_RELEASE` fires on every stale `release()` until the stacker calls `claim()` again. The fault is not limited to one per expiry.
- **Releases from other stackers:** a `release()` from a stacker that never held the lift, or that has claimed since, returns `false` with no fault.
- **Lease start time:** a handed-over lift's lease starts when the handoff happens, using the clock.
- **Duplicate claims:** two threads claiming with the same `id` at once aren't specially handled. Each gets its own place in the queue.