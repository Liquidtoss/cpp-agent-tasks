LIFT-214 is done: `LiftArbiter` now grants the lift first come, first served, recovers it from faulted stackers, and rejects stale releases. The normal, AddressSanitizer/UBSan and ThreadSanitizer builds are free of warnings. Both test programs passed 100 runs in a row in each. Nothing is committed.

**⚠️ Before you deploy:**
- **Heartbeats aren't there yet.** `Stacker::transfer_tray()` doesn't send any, so once `poll()` is running, any move longer than 2 s loses the lift mid-move and the next stacker is granted it. Until the motion team adds heartbeats, pass a lease longer than the slowest move.
- **`poll()` has no caller in this repo.** The control loop has to call it, or a faulted stacker still blocks the line.
- **Losing the lease doesn't stop the machine.** The arbiter can't halt a stacker that is still moving. It only finds out when `heartbeat()` or `release()` returns `false`.

## Changes
- **`arbiter.hpp`, `arbiter.cpp`:** these add the claim queue, the lease, `heartbeat()`, `poll()` and the `bool` result from `release()`. Faults are raised after unlocking.
- **`tests/test_arbiter_lease.cpp` (new):** covers ordering, lease limits, recovery, stale releases and late wake-ups.
- **`README.md`:** describes the lease and the need to call `poll()`.
- **Separate condition variable per claim:** with a shared one, my tests showed that a stalled stacker thread could block `poll()` on this machine's glibc (2.39).

No files owned by other teams were changed.

## Decisions the ticket doesn't settle
1. **Claiming again while holding** doesn't restart the lease; only `heartbeat()` does.
2. **Expiry only happens in `poll()`.** A late heartbeat or release still counts if it arrives before `poll()` notices.
3. **Lease expires before the waiting thread wakes:** `claim()` doesn't return without the lift. It waits again in its original place, and the expiry fault is still raised.
4. **Overlapping claims by the same stacker** (for example after a controller reset) share one place in line and one grant. `waiting()` counts that stacker once.
5. **Repeated stale releases** each raise `LIFT_STALE_RELEASE` until that stacker claims again.
6. **Releases by a stacker that never lost the lift to expiry** return `false` without raising a fault.