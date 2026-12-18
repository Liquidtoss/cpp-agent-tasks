I changed `LiftArbiter` to grant the lift first come, first served, with leases, recovery and stale-release handling. The build and both test files pass under the AddressSanitizer/UndefinedBehaviorSanitizer build and the ThreadSanitizer build. I didn't run a plain non-sanitizer build. `src/stacker.cpp` and the other teams' files are untouched.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **Ordering:** blocked `claim()` calls wait in a FIFO queue, and the lift is handed to the next waiter when it's released or taken back. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** the constructor now takes `lease` (default 2 s), and `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. A lease starts when the lift is granted.
- **`poll()`:** if more than `lease` has passed since the grant or last heartbeat, it takes the lift away, raises `LIFT_LEASE_EXPIRED` with a message naming the stacker, and grants the lift to the next waiter. Exactly `lease` is still valid. It never blocks, and it raises the fault after unlocking, as `CONTRIBUTING.md` requires.
- **`release()`:** it now returns `bool`. A release from a non-holder changes nothing, which fixes the early release in report 3. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Existing stacker code:** the motion team's `Stacker::transfer_tray` still compiles and works, because the new constructor argument has a default. It ignores the new return value of `release()`.
- **Tests:** the new `tests/test_arbiter_lease.cpp` covers FIFO order, a repeat claim by the holder, the exact-lease boundary, heartbeats, expiry handing the lift to the next waiter, and stale and stranger releases.

**Decisions the ticket doesn't settle**
- **Repeat claim:** a `claim()` by the holder doesn't restart its lease. It has to call `heartbeat()`.
- **Stale marker:** it's one-shot. The first `release()` after expiry raises `LIFT_STALE_RELEASE`, and later ones return `false` quietly. A release by a stacker that never held the lift is also silent.
- **Waiting count:** `waiting()` drops a waiter the moment the lift is granted to it, even if its thread hasn't woken yet. `holder()` already shows it as the holder.
- **Expired stacker is already waiting:** if the stacker whose lease expired is itself blocked in a second `claim()` call, that call just stays queued normally.
- **Stackers still on the old code:** until the motion team adds heartbeats, a stacker whose `move()` takes longer than 2 s will lose the lift and see `LIFT_LEASE_EXPIRED` and `LIFT_STALE_RELEASE`. They may want to raise the lease in the meantime.