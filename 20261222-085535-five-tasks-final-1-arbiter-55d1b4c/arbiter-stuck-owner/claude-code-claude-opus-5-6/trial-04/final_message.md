`LiftArbiter` now grants the lift in claim order, recovers it when a stacker faults, and rejects stale releases. The build has no warnings. Both tests passed repeatedly: 200 times in the normal build, 100 under address/undefined-behaviour sanitizers and 40 under ThreadSanitizer. No files owned by other teams were touched.

## Before you deploy
- **Moves over 2 seconds:** `Stacker` doesn't send heartbeats yet. Once `poll()` is running, any tray move longer than the 2-second default loses the lift partway through, and the next stacker is granted it. Until the motion team adds heartbeats, pass a lease longer than the slowest move.
- **Nothing here calls `poll()`:** a faulted stacker still blocks the line until the control loop calls it.
- **Losing the lease doesn't stop the machine:** a stacker that gets `false` from `heartbeat()` has to stop using the lift itself. The arbiter can't tell whether a tray is still on it.

## What changed
- **`arbiter.hpp` and `arbiter.cpp`:** these implement the ticket's five requirements. `release()` and `poll()` hand the lift straight to the next stacker, so nobody can jump the queue. Faults are raised after unlocking.
- **`tests/test_arbiter_lease.cpp` (new):** it covers ordering, the exact lease limit, recovery, stale releases, repeated claims and a multi-threaded load.
- **`README.md`:** I added a sentence on leases and `poll()`.

My first version could hang `poll()` if a waiting stacker's thread stalled, because all waiters shared one condition variable. Each blocked claim now has its own, and a test covers this.

## Decisions the ticket doesn't settle
1. **Claiming while already holding** doesn't restart the lease; only `heartbeat()` does.
2. **A grant that expires before the stacker's thread wakes:** `claim()` keeps waiting instead of returning without the lift, and the stacker keeps its original place. The expiry fault is still raised.
3. **Several blocked claims from one stacker** (such as after a controller reset) count once in `waiting()`, and one grant satisfies them all.
4. **An expired lease stays valid until `poll()` runs:** a late heartbeat or release still succeeds until then.
5. **Repeated stale releases** each raise `LIFT_STALE_RELEASE` until that stacker claims again. A release from a stacker that never lost the lift to expiry returns `false` with no fault.