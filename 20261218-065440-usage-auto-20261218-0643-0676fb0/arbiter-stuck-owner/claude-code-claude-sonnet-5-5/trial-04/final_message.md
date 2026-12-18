`LiftArbiter` now serves claims first come, first served, uses leases, recovers from a stuck holder, and ignores stale releases. It builds, and the existing test and the new tests pass in a plain build and under ThreadSanitizer and AddressSanitizer/UBSan. I didn't touch any other team's files, and `src/stacker.cpp` compiles and works unchanged.

**What changed**
- **Arbiter** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`):
  - **Ordering:** claims are queued in a FIFO. When the lift is released or taken away, it goes straight to the next waiter, so nobody can jump the queue.
  - **Lease and heartbeat:** the constructor takes a `lease` that defaults to 2 s. `heartbeat(id)` restarts the lease and returns `true` only for the holder.
  - **Recovery:** `poll()` takes the lift away once the lease has been exceeded; exactly `lease` is still valid. It then raises `LIFT_LEASE_EXPIRED` naming the stacker and grants the lift to the next waiter. It never blocks, and it raises the fault after unlocking, as `CONTRIBUTING.md` requires.
  - **Releases:** `release()` returns `bool`. A release from a stacker that isn't the holder changes nothing, which is what stops the wrong-stacker release in report 3. `LIFT_STALE_RELEASE` is raised only for a stacker that lost the lift through lease expiry and hasn't called `claim()` since.
- **New tests** (`tests/test_arbiter_lease.cpp`): they use a fake clock and cover FIFO order with five waiters, re-claim by the holder, and the exact-lease boundary. They also cover heartbeat, expiry hand-off, the fault messages, stale and stranger releases, and re-claiming after expiry.

**Decisions the ticket doesn't settle**
- **Re-claim by the holder:** it returns immediately and does not restart the lease. Only `heartbeat()` does that.
- **Repeated stale releases:** `LIFT_STALE_RELEASE` is raised on every stale `release()` until that stacker calls `claim()` again. A release from a stacker that never held the lift, or a second release after a normal one, returns `false` with no fault.
- **Lease for the next waiter:** it starts when the lift is granted to them, at the `poll()` or `release()` that hands it over.
- **Slow-waking waiter:** if a waiter is granted the lift but expires before its thread wakes, its `claim()` still returns. The lift is already gone, so that stacker's later `release()` is stale. This window is tiny but it exists.
- **`waiting()`:** it counts queued claims only. A waiter that has been granted the lift but hasn't woken yet is no longer counted.
- **Stacker lease risk:** `Stacker` doesn't send heartbeats yet, so any move that takes longer than the lease will lose the lift. The motion team should add heartbeats, or you could set a longer lease until they do.