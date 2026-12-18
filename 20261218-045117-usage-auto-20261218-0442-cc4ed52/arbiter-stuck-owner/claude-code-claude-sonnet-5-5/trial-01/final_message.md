`LiftArbiter` now has first-come-first-served claims, leases, `poll()` recovery and stale-release detection. The build passes and both tests pass. I also ran them under ThreadSanitizer with no problems. I didn't run the address sanitizer build.

**Changes**
- `include/lift/arbiter.hpp` and `src/arbiter.cpp`:
  - **Ordering:** Waiting stackers sit in a FIFO queue. When the lift is released or taken away, it goes straight to the head of the queue, so `holder()` changes immediately. A `claim()` by the current holder returns at once and keeps its grant.
  - **Leases:** The constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. The lease starts when the lift is granted.
  - **Recovery:** `poll()` takes the lift away when more than `lease` has passed since the grant or last heartbeat. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter. It never blocks. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
  - **Releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This should stop the third field report, where a stale release freed a lift another stacker was using.
- `tests/test_arbiter_lease.cpp` is new. It covers FIFO order, re-claim, the exact-lease boundary, heartbeats, expiry handing the lift on, both fault codes, and stale-release behavior. It uses a manual clock.
- `src/stacker.cpp` and `tests/test_arbiter_basic.cpp` are untouched. `stacker.cpp` still compiles, and it ignores the new `bool` from `release()`.

**Decisions the ticket doesn't settle**
- `waiting()` counts only stackers still queued. Once the lift is granted, a stacker no longer counts, even if its thread hasn't woken yet.
- A stacker's "lost the lift to expiry" flag stays until it calls `claim()` again, as the ticket words it. A repeated stale `release()` therefore raises `LIFT_STALE_RELEASE` again each time.
- A lease granted by a hand-off, after a release or an expiry, starts at the moment of the hand-off.
- Until the motion team adds heartbeats, `src/stacker.cpp` never sends one. Any `move()` that takes longer than the lease (2 s by default) will lose the lift the next time `poll()` runs. They will probably want a longer lease, or the heartbeats, before `poll()` is wired into the control loop.
- If the same stacker id has two `claim()` calls blocked at once, each gets its own queue entry. I treated that as a caller error and didn't guard against it.