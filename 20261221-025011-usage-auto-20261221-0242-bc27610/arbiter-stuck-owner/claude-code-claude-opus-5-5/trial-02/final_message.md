I've reworked `LiftArbiter` to fix all three field issues. It builds without warnings. The existing test and a new test file both pass in a normal build, under AddressSanitizer/UBSan, and under ThreadSanitizer, and the new test passed 20 more runs in a row under ThreadSanitizer. I only edited `include/lift/arbiter.hpp` and `src/arbiter.cpp` and added `tests/test_arbiter_lease.cpp`. I haven't committed anything, and there's an untracked `build/` directory left over from building.

## What changed

- **First come, first served:** stackers waiting in `claim()` now join a queue. When the lift is freed (by `release()` or by an expired lease), it is handed directly to the stacker at the front. Before, any waiting stacker could grab it, which is how one stacker got starved. A `claim()` from the current holder returns straight away and keeps its grant.
- **Leases:** the constructor now takes a lease length, defaulting to 2 s. The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery:** `poll()` takes the lift away only when *more* than the lease has passed (exactly the lease is still valid). It raises `LIFT_LEASE_EXPIRED` with the stacker's id in the message and hands the lift to the next waiting stacker. It never waits for the lift; it only takes the internal lock briefly.
- **Stale releases:** `release()` now returns `bool` and does nothing unless the caller actually holds the lift, which fixes report 3. If the caller lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults are raised after the lock is released,** as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter to check this doesn't deadlock.
- `waiting()` is now the length of the queue.
- `src/stacker.cpp` compiles and works unchanged. It ignores the new return value of `release()`, so I didn't mark it `[[nodiscard]]`.

**New tests** (`tests/test_arbiter_lease.cpp`, using a fake clock):
- waiters get the lift in claim order;
- a holder can claim again without blocking or losing the grant;
- heartbeat results, the exactly-at-lease boundary and expiry one millisecond later;
- an expired lease passes to the next waiter, whose lease starts at that point;
- stale release handling, and how calling `claim()` again clears it;
- three real `Stacker`s running 600 transfers alongside a polling loop, checking that two stackers are never on the lift at once.

## Decisions the ticket doesn't settle

1. **Leases are only enforced in `poll()`.** If a lease has run out but `poll()` hasn't run yet, the holder can still send a heartbeat (which revives the lease) or release normally. So a lost lease can go unnoticed for up to one 100 ms control-loop tick.
2. **Repeated stale releases each raise a fault.** A stacker stays marked as stale until it calls `claim()` again, so every stale `release()` in between raises `LIFT_STALE_RELEASE`, not just the first.
3. **Wrong releases from other stackers are silent.** A `release()` from a stacker that doesn't hold the lift and didn't lose it through expiry returns `false` with no fault.
4. **Two `claim()` calls with the same id:** if they're both waiting and one is granted, the other stays in the queue rather than being let through as "the holder". The "returns immediately" rule only applies if the stacker already holds the lift when `claim()` starts.
5. **A granted stacker counts as no longer waiting** at the moment it's handed the lift, even if its thread hasn't woken up yet.
6. **Expiry while still moving:** a stacker that is still moving when its lease expires loses the lift. Its later `release()` returns `false` and raises the stale fault. Until the motion team adds heartbeats, any transfer longer than the lease will hit this, so the 2 s default needs to be longer than the slowest move, or the heartbeats need to ship before this change goes live.
7. **No shutdown behaviour:** destroying the arbiter while stackers are blocked in `claim()` is still not handled, same as before.
8. **Fault message wording** is mine, for example "stacker 7 lost the lift: no heartbeat within the lease".