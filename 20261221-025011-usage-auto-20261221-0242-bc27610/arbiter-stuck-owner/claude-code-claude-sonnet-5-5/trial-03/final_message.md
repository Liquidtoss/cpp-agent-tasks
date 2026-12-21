I changed `LiftArbiter` to give the lift in FIFO order, to expire leases, and to reject stale releases. It builds and both test executables pass under AddressSanitizer/UBSan and ThreadSanitizer. I didn't run a plain non-sanitizer build.

**Changes** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`, new `tests/test_arbiter_lease.cpp`)
- **FIFO:** each `claim()` takes a ticket and waits in a queue. The lift goes to the front ticket on `release()` or lease expiry. Waiters wait only on their own ticket, so nobody gets starved. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases:**
  - The constructor takes `lease`, defaulting to 2 s.
  - A lease starts when the lift is granted, including when it is handed to a waiter.
  - `heartbeat(id)` restarts the lease and returns true only for the holder.
- **Recovery:**
  - `poll()` expires the lease only if *more than* `lease` has passed, so exactly `lease` is still valid.
  - On expiry it hands the lift to the next waiter and raises `LIFT_LEASE_EXPIRED` naming the stacker.
  - `poll()` never blocks.
- **Stale release:**
  - `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged.
  - If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Locking:** `FaultLog::raise()` is always called after the mutex is released, as `CONTRIBUTING.md` requires.
- **Unchanged files:** `src/stacker.cpp` and the other teams' files are untouched. It still compiles and works, because it ignores the new `bool` return value.

**Decisions the ticket doesn't settle**
- **Lease checks are lazy.** A holder whose lease has run out but hasn't been polled yet still holds the lift. It can `heartbeat()` or `release()` normally and keeps the lift. Only `poll()` takes it away.
- **Repeated stale releases.** Each stale `release()` raises `LIFT_STALE_RELEASE` again, until that stacker calls `claim()`. The ticket says "hasn't called `claim()` since", so I kept it literal.
- **Unknown stackers.** A `release()` from a stacker that never held the lift, or that gave it up itself, returns `false` with no fault.
- **Same stacker claiming twice.** A stacker that is already queued and calls `claim()` from another thread gets a second queue entry. I didn't add de-duplication.
- **Waiters are never dropped.** A queued stacker that faults while waiting stays in the queue and will eventually be granted the lift. Its lease then expires after `lease`.
- **Existing tests unchanged.** I didn't touch `tests/test_arbiter_basic.cpp`. The new tests are in `tests/test_arbiter_lease.cpp` and use a manual clock.