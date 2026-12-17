`LiftArbiter` now serves stackers first come, first served, expires leases, and ignores stale releases. It builds and passes all tests (the existing one and my new one) under both the AddressSanitizer/UBSan and ThreadSanitizer builds.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, and a new `tests/test_arbiter_lease.cpp`)
- **Ordering:** blocked `claim()` calls queue in arrival order. When the lift is released or taken away, it is handed straight to the head of the queue. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:**
  - The constructor takes `lease`, defaulting to 2 s.
  - `heartbeat(id)` restarts the lease and returns `true` only for the holder.
  - A lease starts when the lift is granted, including a handoff to a waiter.
- **`poll()`:** if more than `lease` has passed, it revokes the lift, hands it to the next waiter and raises `LIFT_LEASE_EXPIRED` naming the stacker. Exactly `lease` is still valid. It never blocks.
- **`release()`:** returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`. This fixes the wrong-stacker release you saw after the restarts.
- **Faults:** both faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **Compatibility:** `src/stacker.cpp` and the other teams' files are untouched. It compiles and works as before, because ignoring `release()`'s return value is fine.
- **New tests:** they cover first-come-first-served order, holder re-claim, the exactly-`lease` boundary, heartbeat, expiry handoff, fault codes and messages, and the stale-release cases.

**Decisions the ticket doesn't settle**
- **Stale flag:** it stays set until that stacker calls `claim()` again, so repeated stale `release()` calls each raise `LIFT_STALE_RELEASE`.
- **Stalled stackers (needs motion's decision):** `stacker.cpp` doesn't send heartbeats yet. Until it does, any stacker whose move runs longer than the lease (2 s by default) will lose the lift mid-move. Motion needs to add heartbeats, or the lease needs raising when the arbiter is constructed.
- **One expiry per `poll()`:** this is enough because the new holder's lease starts at the handoff.
- **Fake clock:** the new test drives time with its own fake clock, as `CONTRIBUTING.md` requires.