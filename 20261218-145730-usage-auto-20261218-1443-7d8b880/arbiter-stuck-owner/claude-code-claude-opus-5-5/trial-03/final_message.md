I changed `LiftArbiter` to fix all three field reports in LIFT-214. The code builds with no warnings, and both the existing test and the new one pass in the normal, AddressSanitizer and ThreadSanitizer builds. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added one new test file; I didn't touch any file owned by another team, and `src/stacker.cpp` compiles and works unchanged. Nothing is committed; the three build directories are left untracked in the tree.

## Changes
- **First come, first served (report 1):** each `claim()` takes a numbered ticket and waits in a queue. When the lift is freed, it goes straight to the front of the queue, so another stacker can't jump in. A `claim()` from the stacker that already holds the lift returns immediately. `waiting()` returns the length of the queue.
- **Leases and recovery (report 2):** the constructor takes a lease length (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it. `poll()` never waits for the lift: if more than the lease has passed (exactly the lease is still valid), it takes the lift away, grants it to the next waiting stacker, and raises `LIFT_LEASE_EXPIRED` naming both stackers. Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases (report 3):** `release()` returns `bool` and only works for the stacker that holds the lift. A stacker that lost the lift to an expired lease and hasn't called `claim()` since also gets `LIFT_STALE_RELEASE`.
- **A hang I found and fixed:** a stacker could be granted the lift and then lose it to `poll()` before its thread woke up. With a "do I hold the lift?" check, that stacker would block forever. Instead it wakes up once it has been granted the lift, even if the grant has since been taken away.
- **New tests in `tests/test_arbiter_lease.cpp`:** queue order with four waiters, a repeat claim by the holder, release and heartbeat by a stacker that doesn't hold the lift, the exact lease boundary, a heartbeat extending the lease, handing the lift on after expiry, the new holder's lease starting at its grant, stale releases, the hang above, a fault log that calls back into the arbiter, and a stress run with four `Stacker`s.

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` and a new grant do.
2. **A stale-release fault repeats.** Each `release()` from an expired stacker raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again; there is no one-alarm-only rule.
3. **A wrong release that isn't stale raises nothing.** It just returns `false`.
4. **`claim()` can return without the lift.** If a stacker's lease expires between being granted and its thread waking, `claim()` still returns, but `holder()` no longer names it. Until the motion team adds heartbeats, a transfer that runs past the lease can lose the lift mid-move. That stacker's later `release()` then returns `false` and raises `LIFT_STALE_RELEASE`.
5. **`waiting()` drops when the lift is granted,** not when the woken thread actually leaves `claim()`.
6. **Duplicate claims queue twice.** If two threads claim with the same ID at once, both are queued; I didn't add a guard for this.
7. **Fault wording.** Expiry reads "stacker N lost the lift: lease of X ms expired; lift granted to stacker M" (the last part only when someone was waiting). Stale release reads "stacker N released the lift after its lease expired; ignored".
8. **No `[[nodiscard]]` on `release()`/`heartbeat()`.** It would cause warnings in `stacker.cpp`, which ignores the return value.

The motion team should know that once heartbeats are in, a stacker has to send them during any move that lasts longer than the lease.