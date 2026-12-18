I changed `LiftArbiter` to do everything the ticket asks. It builds, and both the existing test and the new one pass, including under ThreadSanitizer. I did not run the AddressSanitizer build.

**What changed**
- **Order:** `claim()` now queues waiters in arrival order, and `release()` and `poll()` hand the lift directly to the front of the queue. If the holder calls `claim()` again, it returns immediately and its lease is not restarted. `waiting()` counts only the stackers still blocked.
- **Leases:** the constructor takes a `lease` (default 2 s). A lease starts at the grant, and `heartbeat(id)` restarts it for the holder and returns `false` for anyone else.
- **Recovery:** `poll()` takes the lift only if more than `lease` has passed, so exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` naming the stacker, then grants the lift to the next waiter. It never blocks, and the fault is raised after the lock is released, as `CONTRIBUTING.md` requires.
- **Stale releases:** `release()` returns `bool`. A call from a non-holder leaves the grant unchanged. It also raises `LIFT_STALE_RELEASE` if that stacker lost the lift through expiry and hasn't called `claim()` since. This fixes the report where a stacker released the lift while another was using it.
- **New test:** `tests/test_arbiter_lease.cpp` uses a fake clock. It covers first-come-first-served order, re-claiming while holding, the exactly-`lease` boundary, heartbeats, expiry handing the lift on, the stale-release fault, and `poll()` freeing the lift when nobody is waiting.
- **Untouched:** `src/stacker.cpp`, `stacker.hpp` and the other teams' files.

**Decisions the ticket doesn't settle**
- **Motion team's code:** `Stacker::transfer_tray` never sends heartbeats. Any move that takes longer than the lease (2 s by default) will lose the lift once the control loop starts calling `poll()`. The motion team needs to add heartbeats before `poll()` is switched on.
- **Repeated stale releases:** a stacker that expired and then calls `release()` repeatedly raises `LIFT_STALE_RELEASE` each time, until it calls `claim()` again.
- **Unknown stackers:** a release from a stacker that never held the lift and never expired returns `false` with no fault.
- **Expired but not yet polled:** a holder whose lease has run out but who hasn't been polled yet can still heartbeat and release normally. Expiry only happens inside `poll()`.
- **Lease on re-claim:** a re-claim by the holder does not count as a heartbeat.
- **Same stacker waiting twice:** two threads using the same `StackerId` at once is not handled specially. Each gets its own place in the queue.

The `build/` directory is untracked build output.