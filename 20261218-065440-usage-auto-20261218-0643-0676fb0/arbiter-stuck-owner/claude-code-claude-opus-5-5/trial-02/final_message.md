I've rewritten `LiftArbiter` to fix all three field issues. It builds without warnings, and both tests (the existing one and my new one) passed five runs in a row in each of the plain, AddressSanitizer/UBSan and ThreadSanitizer builds. I haven't committed anything. I didn't touch any file that `CONTRIBUTING.md` says another team owns, and `src/stacker.cpp` compiles and works unchanged.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (issue 1):** each blocked `claim()` joins a queue. When the lift is released or a lease expires, the arbiter gives it directly to the stacker at the front, so the lift is never left free while someone is waiting and no stacker can jump ahead of the queue. `waiting()` is the length of that queue.
- **Leases (issue 2):** the constructor takes a lease length (default 2 s), and a lease starts when a stacker is granted the lift, not when it calls `claim()`. `heartbeat(id)` restarts the lease for the holder.
- **Recovery (issue 2):** `poll()` only takes the lock briefly, so it never waits for the lift. If more than the lease has passed (exactly the lease is still valid), it takes the lift away, hands it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker.
- **Stale releases (issue 3):** `release()` returns `bool` and only acts if the caller holds the lift. A stacker that lost the lift through expiry stays marked until it calls `claim()` again; until then each of its `release()` calls returns `false` and raises `LIFT_STALE_RELEASE`.
- Both faults are raised after the lock is released, as `CONTRIBUTING.md` requires.

**`tests/test_arbiter_lease.cpp` (new)**
It uses a fake clock and a fault log that calls back into the arbiter. It covers:
- strict claim order with five waiting stackers;
- three stackers looping on the lift, with every one getting a fair share;
- a re-claim by the holder returning immediately;
- the lease boundary (exactly the lease is fine, 1 ms more expires);
- an expired lease handing the lift to the next stacker;
- stale and unrelated releases;
- the lease starting at the grant;
- `poll()` not blocking.

The three-stacker test only checks that the busiest stacker gets at most twice the turns of the least busy one. A tighter check was flaky because the lift can be briefly free between turns, so `test_fifo` is what checks the exact order.

## Decisions the ticket doesn't settle
1. **The motion team needs heartbeats before long moves ship.** `Stacker::transfer_tray` never calls `heartbeat()`, so any move longer than 2 s will now have its lift taken away and get `LIFT_STALE_RELEASE` when it finishes. Until they add heartbeats, a line could pass a longer lease to the constructor.
2. **A re-claim by the holder doesn't restart the lease.** It "keeps its grant" without counting as a heartbeat. Otherwise, a stacker stuck calling `claim()` in a loop could keep the lift forever.
3. **Only `poll()` ends a lease.** If the lease has run out but `poll()` hasn't run yet, the stacker still holds the lift, so `heartbeat()` returns `true` and `release()` succeeds. Expiry is decided in one place, at the control loop's 100 ms resolution.
4. **Hand-off and fault order in `poll()`:** the next stacker gets the lift in the same step as the expiry, and the fault is raised just after. Raising it in between would have meant releasing the lock and leaving the lift briefly free, so another stacker could grab it ahead of the queue.
5. **Stale-release faults repeat:** each stale `release()` raises the fault again until that stacker calls `claim()`.
6. **Other `false` releases are silent:** a release by a stacker that never held the lift (or is still waiting for it) returns `false` without a fault.
7. **Same stacker in two threads:** if two threads call `claim()` with the same id while someone else holds the lift, both are queued and served in turn. They don't share one grant.
8. **The arbiter can't be copied**, since it hands out references to queued waiters.