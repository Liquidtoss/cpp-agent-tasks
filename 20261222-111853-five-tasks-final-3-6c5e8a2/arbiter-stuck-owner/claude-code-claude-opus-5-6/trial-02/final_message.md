`LiftArbiter` now does everything LIFT-214 asks for. The build has no warnings, and the existing test and the new test each passed 20 runs in a row in the normal, address-sanitizer and thread-sanitizer builds. Nothing is committed.

**Before you deploy:** `Stacker` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) will lose the lift mid-move, and the next stacker will be let in. Until the motion team adds heartbeats, either hold off on calling `poll()` or set a lease longer than the slowest move. Nothing in this repository calls `poll()` yet, so the control loop still needs that change. Without it, a faulted stacker still blocks the line.

## Changes
- **`arbiter.hpp` and `arbiter.cpp`:**
  - Waiting stackers now form a first-come, first-served queue. The lift passes directly to the oldest one, so a later `claim()` can't jump in.
  - I added the lease, `heartbeat()` and `poll()`, and `release()` now checks who holds the lift.
  - Faults are raised only after the lock is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp` (new):** covers ordering, the exact lease limit, recovery, stale releases, a fault log that calls back into the arbiter, and several stackers competing at once.
- No files owned by other teams were changed.

## Decisions the ticket doesn't settle
1. **Late heartbeats count:** if the lease has run out but `poll()` hasn't acted yet, the holder's heartbeat still succeeds and restarts the lease. `release()` also still works at that point.
2. **Claiming again doesn't extend the lease:** if a reset stacker calls `claim()` while it still holds the lift, it keeps the time left on its old lease. It must send a heartbeat to restart it.
3. **Recovery comes before the alarm:** `poll()` passes the lift on before raising `LIFT_LEASE_EXPIRED`, so a slow fault log doesn't delay the next stacker. It assumes the lift is safe to reuse, because the arbiter can't tell whether the faulted stacker is physically clear.
4. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again. An ordinary wrong release, such as a double release, only returns `false`.
5. **Two waiting claims from the same stacker:** each keeps its own place in the queue and gets its own turn. If the first caller is gone after a reset, its turn ends when the lease expires.
6. **An old release after a new claim:** grants are tracked only by stacker ID. If a stacker has claimed the lift again, a leftover `release()` from before its reset counts as valid. Preventing that would need a token per grant, which means changing the interface.