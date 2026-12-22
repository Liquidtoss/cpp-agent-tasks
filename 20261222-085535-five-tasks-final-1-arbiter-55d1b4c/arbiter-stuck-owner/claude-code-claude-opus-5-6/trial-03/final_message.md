`LiftArbiter` now does everything LIFT-214 asks for: it grants the lift first come, first served, recovers it after a stacker fault, and rejects stale releases. It builds without warnings. The existing test and the new one passed 20 runs in a row in each of the normal, address/UB-sanitizer and thread-sanitizer builds.

**⚠️ Before this goes on the machine:** `src/stacker.cpp` doesn't send heartbeats yet. Once `poll()` is running, any tray move longer than the lease (2 s by default) loses the lift mid-move, and the next stacker is granted it while the first may still be on it. Until the motion team adds heartbeats, either set a lease longer than the slowest move or hold off calling `poll()`. The control loop isn't in this repo, so someone also needs to add the `poll()` call there; without it, leases never expire.

## What changed
- **Order:** blocked `claim()` calls wait in a queue. `release()` and `poll()` hand the lift directly to the oldest waiter, so a newer claim can't jump in.
- **Leases and recovery:** I added the lease constructor argument, `heartbeat()` and `poll()`. The next stacker is granted the lift before `LIFT_LEASE_EXPIRED` is raised, and faults are never raised under the lock.
- **Releases:** `release()` returns `bool` and only the holder can release. This resolves the `TODO(LIFT-187)` in the code. `LIFT_STALE_RELEASE` is raised as specified.
- **Tests and docs:** the new tests are in `tests/test_arbiter_lease.cpp`, and the README has a short section on leases and faults. I didn't edit any files owned by other teams.

## Decisions the ticket doesn't settle
- **Claiming again while holding** doesn't restart the lease; only `heartbeat()` does.
- **Only `poll()` expires a lease.** A heartbeat or release that arrives late, but before the next `poll()`, still succeeds.
- **Repeated stale releases** each raise the fault until that stacker calls `claim()` again. The stale state clears when `claim()` starts, not when the lift is granted.
- **Other invalid releases**, such as a double release or one from a stacker that never held the lift, return `false` without a fault.
- **A stacker that faults while waiting** keeps its place in the queue. It is granted the lift in turn, then loses it one lease later if it sends no heartbeat.
- **Two blocked claims with the same ID** count as separate places in the queue. If a stacker resets while waiting and claims again, its old claim may be granted first.
- **Lease values aren't validated.** With zero or a negative lease, the lift is taken away almost immediately.