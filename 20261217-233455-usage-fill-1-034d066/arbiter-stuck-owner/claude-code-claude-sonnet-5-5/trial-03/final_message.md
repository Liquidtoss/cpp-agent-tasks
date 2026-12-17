I changed `LiftArbiter` to cover all five points. The build and tests pass, both normally and under ThreadSanitizer: the existing `test_arbiter_basic` plus the new `tests/test_arbiter_lease.cpp`. I didn't run the AddressSanitizer build.

## Changes

I only edited `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added the new test file. `stacker.cpp` is untouched and still compiles. It ignores the new `bool` that `release()` returns.

- **First come, first served:** Blocked `claim()` calls wait in a FIFO queue. When the lift is released or taken away, it is handed straight to the next waiter in the queue. Nobody else can grab it in between. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** The constructor takes `lease`, defaulting to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it for the holder.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, then grants the lift to the next waiter. It never blocks.
- **Stale releases:** `release()` returns `true` only for the holder. For anyone else it returns `false` and changes nothing. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. That is what stopped the wrongful release in report 3.
- **Faults and locking:** Both faults are raised after the mutex is released, as `CONTRIBUTING.md` requires. The test's fault log calls back into the arbiter to check this doesn't deadlock.

## Decisions the ticket doesn't settle

- **`waiting()` after a grant:** It counts stackers still queued. A waiter that has been granted the lift stops counting immediately, even if its thread hasn't woken up yet.
- **Reclaim by the holder:** It does not restart the lease. Only `heartbeat()` does.
- **Stale-release fault:** It is raised on every stale `release()` until that stacker calls `claim()` again, not just once.
- **Strangers:** A `release()` by an id that never held the lift returns `false` with no fault.
- **Lease on a grant:** The lease starts when the lift is granted, not when the waiter's thread wakes up. If a stacker is slow to wake, it loses some of its lease.
- **No `heartbeat()` yet:** The motion team's `Stacker` doesn't call `heartbeat()`, so any transfer that holds the lift longer than 2 s will be expired once `poll()` is running. They need to add heartbeats first, or the lease needs to be longer.
- **Duplicate claims:** If one stacker id has two `claim()` calls blocked at once, each gets its own place in the queue. I didn't add special handling.