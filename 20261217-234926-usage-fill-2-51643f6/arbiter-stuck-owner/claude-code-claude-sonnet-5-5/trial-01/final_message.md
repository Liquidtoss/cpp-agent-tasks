`LiftArbiter` now grants the lift first come, first served, expires leases, and checks who is releasing. It builds and both test executables pass: the existing basic test and a new `tests/test_arbiter_lease.cpp`. A ThreadSanitizer build also passes.

I changed only `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added the new test file. `Stacker` still compiles and works unchanged. It ignores `release()`'s new return value and never sends heartbeats, so until the motion team adds them, `poll()` will expire its grants after the lease.

**What changed**
- **Ordering:** `claim()` calls queue in the order they started. The lift is handed directly to the next waiter inside `release()` or `poll()`. That also means the lease starts at the moment of the grant, not when the waiter wakes up. A holder that calls `claim()` again returns at once and keeps its grant.
- **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away only when more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It only takes the mutex briefly and never waits for the lift. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. Item 3 in the field reports is this case: before, a stale `release()` freed the lift while another stacker was using it.

**Decisions the ticket doesn't settle**
- A repeat `claim()` by the current holder does not restart its lease. Only `heartbeat()` does.
- Every stale `release()` raises `LIFT_STALE_RELEASE`, not just the first one. The stacker only stops counting as stale once it calls `claim()` again.
- `waiting()` still counts a waiter as blocked until its `claim()` call returns. A waiter that has just been granted the lift but hasn't woken up yet is still counted.
- If one stacker ID has two `claim()` calls blocked at once, the arbiter treats them as separate waiters. I didn't add any handling for that.
- The `LIFT_LEASE_EXPIRED` message wording is mine: "Stacker N lost the lift: lease expired without a heartbeat".

I left the `build/` directory in the repo, and it isn't in `.gitignore`.