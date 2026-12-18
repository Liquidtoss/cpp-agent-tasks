`LiftArbiter` now serves stackers first come, first served, expires leases, and handles stale releases. It builds, and both the existing test and the new one pass, including under ThreadSanitizer. I did not run the AddressSanitizer build. I edited only `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. `stacker.cpp` compiles and works unchanged.

**What changed**
- **First come, first served:** blocked `claim()` calls now wait in a queue and get the lift in the order they started. A `claim()` by the current holder returns immediately and leaves its lease alone.
- **Lease and heartbeat:** the constructor takes `lease`, defaulting to 2 s, so the old two-argument form still compiles. `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift only when more than `lease` has passed since the grant or last heartbeat, so exactly `lease` is still valid. It never blocks. It grants the lift to the next waiter, then raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. The fault is raised outside the lock, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. If `id` isn't the holder, nothing changes and it returns `false`. If `id` lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This should stop the third report, where a stacker released the lift while another was using it.

**Decisions the ticket doesn't settle**
- **Repeated stale releases:** every stale `release()` raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again, rather than raising once.
- **Idle stackers:** a `release()` from a stacker that never held the lift, or that already released it, returns `false` and raises nothing.
- **Holder's `claim()`:** a re-`claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- **No heartbeats from `stacker.cpp` yet:** until the motion team adds them, any `move()` that runs longer than the lease (2 s by default) while `poll()` is running gets the lift taken away. The stacker's later `release()` then raises `LIFT_STALE_RELEASE`. Tell the motion team, or construct the arbiter with a longer lease until they add heartbeats.
- **`poll()` and `release()` calls:** `poll()` does nothing when the lift is free. Neither it nor `release()` will block.
- **Lease timing:** it is measured with the injected `Clock`, using the time at the moment of the grant.

I left a `build/` directory in the repo. Delete it if you don't want it.