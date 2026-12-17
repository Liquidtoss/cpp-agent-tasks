`LiftArbiter` now has first-come-first-served grants, leases, expiry recovery and stale-release detection. The build is clean and both tests pass under AddressSanitizer/UBSan and under ThreadSanitizer. I didn't run a build without a sanitizer.

**What changed**
- **Files:** `include/lift/arbiter.hpp` and `src/arbiter.cpp` changed, and I added `tests/test_arbiter_lease.cpp`. `stacker.cpp` and the other teams' files are untouched. The stacker ignores the new `bool` from `release()`, so it still compiles and works.
- **Order:** blocked `claim()` calls wait in a queue, and the lift passes straight to the front waiter. `holder()` shows the new owner immediately, and `waiting()` drops as soon as a waiter is granted. A `claim()` by the current holder returns at once without touching its lease.
- **Leases:** the constructor takes `lease` (default 2 s), and `heartbeat(id)` restarts it. A grant starts the lease, and exactly `lease` elapsed is still valid.
- **`poll()`:** it never blocks. On expiry it takes the lift away, grants it to the next waiter, and raises `LIFT_LEASE_EXPIRED` naming the stacker. It raises after unlocking, as `CONTRIBUTING.md` requires.
- **`release()`:** it returns `true` if the caller held the lift, and hands it to the next waiter. For a non-holder it returns `false` and leaves the grant alone. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Tests:** they cover FIFO order, re-claim, the exact-lease boundary, heartbeats, expiry with and without waiters, stale and unrelated releases, and the stale state clearing on `claim()`.

**Decisions the ticket doesn't settle**
- **Stacker without heartbeats:** `stacker.cpp` doesn't heartbeat yet, so a `move()` longer than the lease will lose the lift once `poll()` runs. The default lease is 2 s. The motion team should add heartbeats, or you could pick a longer lease.
- **Heartbeat before `poll()`:** a late heartbeat succeeds as long as `poll()` hasn't yet taken the lift. Expiry only takes effect when `poll()` runs.
- **Repeat stale releases:** each stale `release()` raises `LIFT_STALE_RELEASE` again until that stacker calls `claim()`. I didn't limit it to one fault per expiry.
- **Re-claim and the lease:** a re-claim by the holder doesn't restart its lease.
- **Duplicate claims:** two concurrent `claim()` calls from the same id each take a queue slot. I didn't deduplicate them.
- **Fault message wording:** the lease fault says "Stacker N lost the lift: lease expired without heartbeat". The stale-release fault says "Stacker N released the lift after its lease expired". The ticket gave no wording.