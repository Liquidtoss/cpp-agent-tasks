I changed `LiftArbiter` to hand out the lift first come, first served, with leases, expiry recovery and stale-release handling. It builds with no warnings. The existing and new tests pass in a plain build and under ThreadSanitizer and AddressSanitizer/UBSan. I didn't commit anything.

**What changed**
- **Files:** `include/lift/arbiter.hpp`, `src/arbiter.cpp`, and a new `tests/test_arbiter_lease.cpp`. `stacker.cpp`, `stacker.hpp`, the platform team's headers and the shared basic test are untouched. `Stacker` still compiles and works, and it ignores the new return value of `release()`.
- **First come, first served:** blocked `claim()` calls queue in the order they started. A release or lease expiry gives the lift straight to the head of the queue, so `holder()` changes at once and a newcomer can't jump the queue. A `claim()` by the current holder returns immediately and keeps the grant.
- **Leases:** the constructor takes `lease` (default 2 s). The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` never blocks. If the holder's lease is more than `lease` old (exactly `lease` is still valid), it takes the lift away. It then grants the lift to the next waiter and raises `LIFT_LEASE_EXPIRED` naming the stacker.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, `LIFT_STALE_RELEASE` is raised as well. This fixes report 3, where a restarted stacker released the lift while another stacker was using it.
- **Locking:** faults are raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Tests:** they use a manual clock and cover FIFO order with three waiters, reclaim by the holder, the exact-lease boundary, heartbeat, hand-off on expiry, and both stale-release cases.

**Decisions the ticket doesn't settle**
- If the lease has run out but `poll()` hasn't run yet, the holder still holds the lift. `heartbeat()` and `release()` from it succeed and rescue it.
- Until the stacker calls `claim()` again, every stale `release()` from an expired stacker raises `LIFT_STALE_RELEASE`, not just the first. A release from a stacker that never held the lift returns `false` silently.
- `claim()` clears the "lost the lift through expiry" mark immediately, even if that claim then has to wait in the queue.
- A stacker that is already queued and calls `claim()` again from another thread gets a second queue entry. I didn't add handling for duplicates.
- **Stacker lease risk:** until the motion team adds heartbeats, `Stacker::transfer_tray` never sends one. Any `move()` that runs longer than the lease (2 s by default) will lose the lift once the control loop starts calling `poll()`. The motion team should either add heartbeats or you should set a longer lease.
- Nothing calls `poll()` yet. The 100 ms control loop has to call it for recovery to happen.