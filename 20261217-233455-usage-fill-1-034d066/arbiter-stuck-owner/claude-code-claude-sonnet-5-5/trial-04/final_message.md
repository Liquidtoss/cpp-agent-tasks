I've changed `LiftArbiter` to hand out the lift first come, first served and to take it back when a lease runs out. The build and both tests pass, including the new `tests/test_arbiter_lease.cpp`. The ThreadSanitizer build also passes. I didn't run the AddressSanitizer build. I left `src/stacker.cpp` and the other teams' files alone.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **Order:** `claim()` puts each waiter in a queue. `release()` and lease expiry give the lift directly to the front of the queue, so a stacker can't be overtaken. A `claim()` by the current holder returns at once and keeps its grant.
- **Leases:** the constructor takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns true only for the holder. The lease starts when the lift is granted.
- **Recovery:** `poll()` takes the lift away once more than `lease` has passed since the grant or last heartbeat. Exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker, then grants the lift to the next waiter. It never blocks. `FaultLog::raise()` is called after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A call from a non-holder returns false and changes nothing. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Existing callers:** the existing `Stacker` calls still compile, and `waiting()` counts only stackers blocked in `claim()`.

**Decisions the ticket doesn't settle**
- A holder's repeat `claim()` doesn't restart its lease. Only `heartbeat()` does.
- Every `release()` from a stacker that lost the lift and hasn't re-claimed raises `LIFT_STALE_RELEASE`, so repeated releases raise it repeatedly. A release from a stacker that never held the lift, or a plain double release, returns false with no fault.
- `waiting()` leaves out a stacker that has just been granted the lift but hasn't woken up yet.
- Each `claim()` call gets its own queue entry. If one stacker id has two threads in `claim()` at once, that isn't handled specially.
- `LIFT_LEASE_EXPIRED` has no unit-specific detail beyond the stacker id in the message.
- Until the motion team adds heartbeats, a `Stacker` that holds the lift for longer than the lease (2 s by default) will lose it at the next `poll()`. Its `release()` will then raise `LIFT_STALE_RELEASE`. `Stacker::transfer_tray` never calls `heartbeat()`, so the motion team needs to add that, or the line needs a longer `lease` until they do.

I left the `build/` directory I created in the working tree. It isn't ignored by git, so delete it or add it to `.gitignore` before committing.