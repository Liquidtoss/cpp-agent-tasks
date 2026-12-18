I changed `LiftArbiter` to meet all five requirements. Nothing is committed. The code builds with no warnings, and both tests pass in the normal, ThreadSanitizer and AddressSanitizer builds. I also ran the new test 20 times in a row in the normal and ThreadSanitizer builds with no failures.

**One thing to deal with before shipping:** the motion team's `Stacker::transfer_tray()` doesn't send heartbeats yet. Until it does, any tray move that holds the lift longer than the lease (2 s by default) will have the lift taken away by `poll()`. Its `release()` call will then return `false` and raise `LIFT_STALE_RELEASE`. Their code still compiles and works when moves are quick, and the new tests check that. Either the heartbeats go in before `poll()` is wired into the control loop, or the lease needs to be longer than the slowest move.

## Changes
- **`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
  - **First come, first served:** each `claim()` takes a ticket and joins a queue. When the lift is freed by `release()` or by lease expiry in `poll()`, it goes straight to the front of the queue. A stacker that releases and immediately claims again therefore can't jump ahead of the others, which was the cause of report 1.
  - **Repeat claims:** a `claim()` by the stacker that already holds the lift returns immediately.
  - **Leases:** the constructor takes the new `lease` argument (default 2 s). The lease starts when the lift is granted. `heartbeat()` restarts it, and `poll()` takes the lift back only when more than `lease` has passed. `poll()` holds the internal lock only briefly and never waits for the lift.
  - **Releases:** `release()` returns `bool`. A release by any stacker other than the holder is ignored, which covers report 3. It raises `LIFT_STALE_RELEASE` only if that stacker lost the lift through expiry and hasn't called `claim()` since.
  - **Faults:** both are raised after the lock is released, as `CONTRIBUTING.md` requires, and both messages say "stacker N".
  - **Clock:** it is read before taking the lock, because the injected clock may lock internally.
  - I didn't add `[[nodiscard]]` to `release()`, because that would make the unchanged `stacker.cpp` produce a warning.
- **`tests/test_arbiter_lease.cpp`** (new file) tests:
  - the order stackers get the lift in, including a holder that releases and claims again
  - a holder calling `claim()` again
  - releases by a stacker that doesn't hold the lift
  - the lease boundary: exactly `lease` keeps the lift, one more millisecond loses it
  - expiry handing the lift to the next waiter, which also unblocks it
  - the stale-release fault, and that it stops once the stacker claims again
  - a fault log that reads the arbiter's state from inside `raise()`
  - three `Stacker`s doing 600 transfers in parallel

I didn't edit any file owned by another team.

## Decisions the ticket doesn't settle
1. **A repeat `claim()` by the holder doesn't restart the lease.** Only `heartbeat()` and a new grant do.
2. **A late `heartbeat()` still counts.** If the lease has run out but `poll()` hasn't run yet, the stacker still holds the lift, so `heartbeat()` returns `true` and restarts the lease. I read the ticket's wording literally here.
3. **The stale-release fault can repeat.** It is raised on every stale `release()` until that stacker calls `claim()` again, not just the first time. Once it has called `claim()`, a release while it is still queued just returns `false` with no fault.
4. **Freeing the lift changes `holder()` and `waiting()` at once.** `holder()` shows the next stacker and `waiting()` drops by one immediately, even if that stacker's thread hasn't returned from `claim()` yet.
5. **One expiry per `poll()`.** The next stacker's lease starts when it is granted, so it can't expire in the same call.
6. **Two threads claiming with the same stacker ID while it doesn't hold the lift each queue separately.** I didn't merge them.
7. **An ordinary bad release raises no fault.** Releasing a free lift, or releasing as a stacker that never held it, just returns `false`.