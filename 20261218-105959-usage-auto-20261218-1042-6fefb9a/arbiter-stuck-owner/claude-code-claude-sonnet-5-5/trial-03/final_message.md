I changed `LiftArbiter` to hand out the lift first come, first served, with leases, `heartbeat()`, `poll()` and stale-release detection. It builds, and the existing basic test and my new test both pass. The new test also passes under ThreadSanitizer. I didn't run the AddressSanitizer build.

**What changed**
- **Files:** I edited `include/lift/arbiter.hpp` and `src/arbiter.cpp`. The new tests are in `tests/test_arbiter_lease.cpp`. `src/stacker.cpp`, `stacker.hpp`, `clock.hpp`, `fault_log.hpp` and the basic test are untouched.
- **Ordering:** `claim()` keeps a queue of blocked claimants in arrival order. `release()` and lease expiry hand the lift straight to the front of the queue, so a newly arriving `claim()` can't jump ahead. A `claim()` by the current holder returns immediately.
- **Leases:** The constructor takes `lease`, defaulting to 2 s. The lease starts at the grant and restarts on `heartbeat()`, which returns whether `id` holds the lift.
- **Recovery:** `poll()` takes the lift away only when more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks. Faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Release:** `release()` now returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, `release()` also raises `LIFT_STALE_RELEASE`.
- **Tests:** The new test uses a manual clock. It covers FIFO order with four waiters, re-claim by the holder, the exact-`lease` boundary, heartbeats, expiry handing the lift to a waiter, stale releases, and `poll()` on a free lift.

**Decisions the ticket doesn't settle**
- **Re-claim:** A `claim()` by the current holder doesn't restart its lease. Only `heartbeat()` does.
- **Repeated stale releases:** Once a stacker has lost the lift to expiry, every `release()` it makes raises `LIFT_STALE_RELEASE` until it calls `claim()` again. This follows the ticket literally.
- **Unrelated releases:** A `release()` by a stacker that never held the lift returns `false` without a fault.
- **Expired stacker still waiting:** If an expired holder calls `claim()` again, it queues behind the current waiters.
- **Same ID claiming twice:** If one ID is blocked in `claim()` on two threads, each call is a separate queue entry. I treated this as a caller bug.
- **Stacker faults not covered:** `src/stacker.cpp` doesn't send heartbeats yet. Any stacker that holds the lift longer than 2 s will be evicted until the motion team adds them. Its `release()` then returns `false` and raises `LIFT_STALE_RELEASE`, and `Stacker` ignores that. If a stacker's motion outlasts the lease, two stackers could be moving at once. That is the same failure as report 3. The motion team needs to add heartbeats, or the lease needs to be longer than their longest motion.

I left the `build/` directory in place. It's untracked and has no `.gitignore` entry.