`LiftArbiter` now grants the lift first come, first served, uses leases, and recovers from a faulted stacker. The build passes, both tests pass, and so does a ThreadSanitizer run. I didn't run the AddressSanitizer build. I haven't committed anything.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`**
  - **Ordering:** each `claim()` that has to wait joins a queue. A release or an expiry hands the lift straight to the head of the queue, so ordering is strict. A `claim()` by the current holder returns immediately and leaves its lease alone.
  - **Lease:** the constructor takes `lease`, defaulting to 2 seconds, so existing two-argument callers still compile. The lease starts when the lift is granted, and `heartbeat(id)` restarts it.
  - **`poll()`:** it never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter and raises `LIFT_LEASE_EXPIRED`, naming the stacker. Exactly `lease` still counts as valid. The fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
  - **`release()`:** it returns `bool`. A release by a non-holder returns `false` and changes nothing. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This fixes the third report, where a restarted stacker released the lift while another stacker was using it.
- **`tests/test_arbiter_lease.cpp`** is a new file with a fake clock. It covers:
  - first-come ordering across four waiters;
  - re-claim by the holder;
  - the exact-lease boundary;
  - heartbeat;
  - expiry that hands the lift to a waiter, including the fault text;
  - a lease that starts at the grant;
  - stale and stranger releases.
- `src/stacker.cpp` is unchanged and still compiles.

## Decisions the ticket doesn't settle
- **Stale-release fault repeats:** every stale release raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. It doesn't fire just once.
- **Expiry only happens in `poll()`:** a late `heartbeat()` or `release()` from the holder still succeeds if `poll()` hasn't run yet.
- **Claim lease:** a re-claim by the holder doesn't restart its lease.
- **No stale fault for strangers:** a release by a stacker that never held the lift returns `false` and raises nothing.
- **Stackers that fault while waiting:** a stacker that faults while waiting in `claim()` stays in the queue. Nothing removes it, and it would be granted the lift and then expire.
- **Waiter lease:** a waiter's lease starts when the lift is granted to it, not when it started waiting.
- **Same ID twice:** two concurrent `claim()` calls with the same ID are treated as separate waiters.
- **Stackers can lose the lift mid-move:** `src/stacker.cpp` doesn't send heartbeats yet, so any move longer than the lease (2 seconds by default) will lose the lift mid-move once `poll()` is running. The motion team needs to add heartbeats, or the lease needs to be configured longer, before `poll()` goes live.