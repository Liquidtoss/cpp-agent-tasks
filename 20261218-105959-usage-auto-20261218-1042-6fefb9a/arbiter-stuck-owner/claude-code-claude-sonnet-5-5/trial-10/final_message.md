I changed `LiftArbiter` to do all five things in the ticket. It builds, and the existing basic test and the new lease test both pass. They also pass in a ThreadSanitizer build. I didn't run the AddressSanitizer build. I didn't touch `src/stacker.cpp`, `stacker.hpp` or the basic test.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **First come, first served:** `claim()` joins a FIFO queue, and the lift is handed directly to the front waiter. Handing it over directly stops a third stacker from jumping in between a release and the waiter waking up. If the holder calls `claim()` again, it returns immediately and the grant stays.
- **Leases:** the constructor now takes `lease`, defaulting to 2 s. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` takes the lift away when more than `lease` has passed. Exactly `lease` is still valid. It then grants the lift to the next waiter and raises `LIFT_LEASE_EXPIRED`, with a message naming the stacker, after dropping the lock. `poll()` never blocks.
- **Stale releases:** `release()` returns `bool`. A call from a non-holder returns `false` and leaves the grant alone. If that stacker lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`. This stops the "released while another stacker was using it" case from item 3.
- **Existing accessors:** `holder()` and `waiting()` work as before. `waiting()` counts only stackers still blocked in `claim()`.
- **Tests:** `tests/test_arbiter_lease.cpp` uses a fake clock. It covers FIFO order, the exactly-`lease` boundary, heartbeats, expiry with handoff, both faults, and stale-release behavior.

**Decisions the ticket doesn't settle**
- A repeat `claim()` by the holder does not restart the lease. Only `heartbeat()` does.
- `LIFT_STALE_RELEASE` is raised on every stale release until that stacker calls `claim()` again. It is not limited to once.
- A release by a stacker that never held the lift, and never lost it to expiry, returns `false` with no fault.
- When the lift is handed to the next waiter, the new holder's lease starts at that moment, not when its `claim()` began.
- `Stacker::transfer_tray` doesn't send heartbeats yet. Until the motion team adds them, any move longer than 2 s will be treated as a fault by `poll()`. The motion team and the control loop owner need to know this before `poll()` goes live.
- I didn't mark `release()` as `[[nodiscard]]`, so the unchanged `stacker.cpp` doesn't get warnings.

I left the `build/` directory in the working tree, untracked.