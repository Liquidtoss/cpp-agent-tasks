`LiftArbiter` now serves waiting stackers in order, uses leases, recovers after a stacker fault, and rejects releases from stackers that don't hold the lift. It builds and both tests pass (the existing one and the new one) in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 50 times under ThreadSanitizer with no failures. Nothing is committed yet.

## Changes
**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served:** each blocked `claim()` joins a queue. When the lift is freed (by `release()` or by expiry), it goes straight to the first stacker in the queue. Previously any thread could grab a free lift, so one stacker could be skipped indefinitely (field report 1). If the holder calls `claim()` again it returns immediately and keeps its grant.
- **Leases:** the constructor takes the lease length (default 2 s). `heartbeat(id)` restarts the lease if `id` holds the lift and returns `false` otherwise. A lease starts at the moment of the grant, including when the lift is handed to a waiting stacker.
- **Recovery:** `poll()` only takes the internal lock briefly and never waits for the lift. If more than the lease has passed (exactly the lease is still valid), it takes the lift away, hands it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED`, e.g. "stacker 42 did not renew its lift lease; lift revoked". This fixes field report 2.
- **Ownership check:** `release()` returns `bool` and does nothing unless the caller holds the lift. This replaces the `TODO(LIFT-187)` and fixes field report 3. A stacker that lost the lift by expiry and hasn't called `claim()` since also gets `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. The test's fault log calls back into the arbiter to check this.
- I made the class non-copyable.

**`tests/test_arbiter_lease.cpp` (new)** uses a manual clock to test:
- order of service, including a holder that releases and immediately claims again
- a repeat `claim()` by the holder
- releases by the wrong stacker and double releases
- the expiry boundary, to the nanosecond
- handing the lift on at expiry, with and without waiting stackers
- stale-release faults and how a new `claim()` clears them
- many threads using the unchanged `Stacker` at once

I didn't touch `src/stacker.cpp` or any other file owned by another team. `Stacker` ignores the new return value of `release()`, which still compiles.

## Decisions the ticket doesn't settle
1. **Stackers without heartbeats:** until the motion team adds them, any `transfer_tray` move longer than the lease will have the lift taken away mid-move once `poll()` runs. This is the biggest risk. Before the control loop starts calling `poll()`, either add the heartbeats first or pass a larger lease when constructing the arbiter.
2. A repeat `claim()` by the holder does **not** restart the lease. Only `heartbeat()` does.
3. Releases by the wrong stacker and double releases return `false` without a fault. Only the expired-lease case raises `LIFT_STALE_RELEASE`.
4. Every stale release raises the fault, not just the first one, until that stacker calls `claim()` again.
5. If a stacker's lease runs out before its blocked `claim()` thread has woken up, `claim()` still returns. That stacker then finds it isn't the holder, and its `release()`/`heartbeat()` calls return `false`.
6. Fault messages name the stacker by its numeric id, e.g. "stacker 42". The exact wording is my choice.