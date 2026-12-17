I've made the changes to `LiftArbiter` in `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and the build and tests pass. That includes the existing `test_arbiter_basic`, and a ThreadSanitizer build is also clean. I added `tests/test_arbiter_lease.cpp`, which uses a manual clock. It covers first-come-first-served order, re-claim by the holder, the lease boundary, heartbeat, expiry handing the lift to a waiter, and stale releases. I didn't run the AddressSanitizer build. `src/stacker.cpp` is unchanged.

## What changed
- **First come, first served:** waiters sit in a queue, and the lift is handed straight to the head waiter on release or expiry. A new `claim()` can't jump ahead of the queue, and a `claim()` by the current holder returns immediately.
- **Leases:** the constructor now takes `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted, including when it's handed to a waiter.
- **Recovery:** `poll()` takes the lift away only when more than `lease` has passed, so exactly `lease` is still valid. It grants the lift to the next waiter, then raises `LIFT_LEASE_EXPIRED` naming the stacker. It takes no blocking waits, and the fault is raised outside the lock.
- **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is untouched, which fixes the "released while another stacker was using it" report. If the stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.

## Decisions the ticket doesn't settle
- A re-`claim()` by the holder doesn't restart its lease. Only `heartbeat()` does.
- A heartbeat after the lease has lapsed but before `poll()` runs still succeeds, because the stacker still holds the lift until `poll()` takes it away.
- A stacker that lost the lift gets `LIFT_STALE_RELEASE` on every `release()` until it calls `claim()` again, not just the first time. A stacker that never held the lift gets `false` with no fault.
- Calling `claim()` clears that stacker's "expired" mark straight away, even if it then has to wait.
- The queue assumes each stacker has at most one `claim()` in flight, which matches how `Stacker` uses it.

## Before this goes live
`Stacker::transfer_tray` doesn't send heartbeats yet. Any move that runs longer than the lease (2 s by default) will lose the lift on the next `poll()`, and its `release()` will then raise `LIFT_STALE_RELEASE`. The motion team needs to add heartbeats, or the machine needs a longer `lease` value, before `poll()` is wired into the 100 ms loop.

`build/` is an untracked build directory from my test run. It isn't part of the change.