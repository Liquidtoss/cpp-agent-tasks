I've reworked `LiftArbiter` to fix all three field reports, and added tests for the new behaviour. The code builds and both test executables pass in the normal, ThreadSanitizer and AddressSanitizer builds. I didn't commit anything.

## Changes
**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` takes a ticket and joins a queue. `release()` and `poll()` hand the lift straight to the stacker at the front of the queue, so a stacker that releases and immediately claims again can't jump ahead of stackers already waiting. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases (report 2):** the constructor now takes a `lease` argument, defaulting to 2 s. The lease starts when the lift is granted. `heartbeat(id)` restarts it and returns `true` only for the holder.
- **Recovery:** `poll()` only takes the mutex briefly and never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, raises `LIFT_LEASE_EXPIRED` naming the stacker, and hands the lift to the next waiter.
- **Stale releases (report 3):** `release()` returns `bool` and checks that the caller holds the lift, so a stacker can no longer release the lift while another stacker is using it. A stacker that lost the lift through lease expiry and hasn't called `claim()` since also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires.

**`tests/test_arbiter_lease.cpp`** (new file) uses a fake clock and a fault log that calls back into the arbiter, so it would deadlock if a fault were raised under the lock. It covers:
- waiters getting the lift in claim order, and no queue-jumping
- a repeat `claim()` by the holder
- heartbeats, and the exact-`lease` boundary
- handing the lift on when a lease expires, with the fault message naming the stacker
- stale releases versus ordinary releases by a stacker that doesn't hold the lift
- `poll()` not blocking
- three unchanged `Stacker`s running concurrently without ever overlapping on the lift

I didn't edit any file another team owns; `stacker.cpp` compiles unchanged and ignores the new `bool` return value.

## Decisions the ticket doesn't settle
1. **The motion team's code will lose the lift on long moves.** `Stacker::transfer_tray` doesn't send heartbeats yet, so with the default 2 s lease, any move longer than 2 s will be taken away by `poll()`. That stacker's later `release()` then raises `LIFT_STALE_RELEASE` and leaves the lift alone, which is the correct behaviour. The motion team should hear about this before it ships.
2. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` does.
3. **`waiting()` counts stackers queued and not yet granted the lift.** A thread that has just been handed the lift and hasn't woken up yet already shows as `holder()`, not as waiting. This keeps the count consistent right after a hand-off.
4. **A stacker stays marked "stale" until it calls `claim()` again.** Every stale `release()` before then raises a fault; the ticket only said "hasn't called `claim()` since".
5. **A `release()` from a stacker that never held the lift, or is only waiting in the queue, returns `false` without raising a fault.**
6. **A missed lease is only noticed on the next control-loop tick.** Expiry is checked only when `poll()` runs, so the lift is taken back up to about 100 ms after the lease ends.
7. **Fault message wording:** `"lift lease expired for stacker N; lift taken away"` and `"stacker N released the lift after its lease had expired"`.
8. **I didn't add `[[nodiscard]]` to the new `bool` returns**, so `stacker.cpp` builds without warnings.