I changed `LiftArbiter` to grant the lift first come, first served and to use leases. The existing basic test and my new lease test pass in a normal build, and both pass again under ThreadSanitizer. I didn't run the AddressSanitizer build. `src/stacker.cpp` and the other teams' files are untouched.

## Changes (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **FIFO:** Waiting stackers sit in a queue and get the lift in the order their `claim()` calls started. A `claim()` by the current holder returns immediately and leaves its grant and lease unchanged.
- **Leases:** The constructor takes a `lease` argument that defaults to 2 s, so existing callers compile as before. `heartbeat(id)` restarts the lease and returns `true` for the holder, `false` for anyone else. The lease starts when the lift is granted.
- **`poll()`:** If more than `lease` has passed, it takes the lift away, grants it to the next waiter and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. Exactly `lease` is still valid. It never blocks, and it raises the fault after releasing the lock, as `CONTRIBUTING.md` requires.
- **`release()`:** It now returns `bool`. A release by a stacker that isn't the holder returns `false` and changes nothing, which fixes the "released while another stacker was using it" report. If that stacker lost the lift through expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- **Existing methods:** `holder()` and `waiting()` work as documented, and `waiting()` is the queue length.
- **New tests:** `tests/test_arbiter_lease.cpp` uses a fake clock. It covers FIFO order, re-claim by the holder, the lease boundary, heartbeat, expiry handing the lift to a waiter, and the expiry fault naming the stacker. It also covers a stale release, which leaves the new holder alone and raises once, and expiry when nobody is waiting.

## Decisions the ticket doesn't settle
- **Stale-release flag:** It stays set until that stacker calls `claim()` again, so repeated stale releases each raise the fault.
- **Re-claim:** A holder's `claim()` doesn't count as a heartbeat.
- **Late heartbeat:** A holder whose lease has run out but who hasn't yet been polled can still heartbeat and keep the lift. Only `poll()` takes it away.
- **Existing stacker:** `Stacker::transfer_tray` never sends heartbeats, so any move that takes longer than the lease will be revoked until the motion team adds them. With the default 2 s lease, that means any move longer than 2 s.
- **Unrelated release:** A release by a stacker that never held the lift returns `false` and raises nothing.
- **Duplicate waiting claims:** The same id calling `claim()` from two threads at once isn't handled. I treated it as a caller bug.