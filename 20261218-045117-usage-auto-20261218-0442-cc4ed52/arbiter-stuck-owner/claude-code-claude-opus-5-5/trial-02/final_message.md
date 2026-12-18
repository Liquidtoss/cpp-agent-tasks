I've changed `LiftArbiter` to fix all three field reports. The code builds with no warnings, and both the existing test and the new one pass in the normal build and in the AddressSanitizer and ThreadSanitizer builds. I didn't touch any file owned by another team, and I haven't committed anything.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** stackers blocked in `claim()` now wait in a queue. When the lift is released or taken away, it goes straight to the front of the queue. A stacker that releases and immediately claims again can no longer jump ahead of the stackers already waiting. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases (report 2):** the constructor takes a lease length, defaulting to 2 s. `bool heartbeat(id)` restarts the lease if `id` holds the lift. A lease starts at the grant, including when the lift is handed from one stacker to the next.
- **Recovery (report 2):** `void poll()` takes the lift away once more than `lease` has passed (exactly `lease` is still valid). It hands the lift to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` naming the stacker, the time elapsed and who got the lift. It only holds the mutex briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` returns `bool` and does nothing unless the caller holds the lift. If the caller lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires.
- `waiting()` is the number of stackers in the queue.
- The class can no longer be copied (it couldn't be before either, because of the mutex).

**`tests/test_arbiter_lease.cpp`** (new) uses a manual clock and a fault log that calls back into the arbiter. It covers:
- waiters getting the lift in claim order, and no queue-jumping
- `claim()` by the holder not blocking
- heartbeat results, and the lease boundary (exactly `lease` vs `lease` + 1 ms)
- handing the lift on after expiry, and leaving it free when nobody is waiting
- fault codes and messages
- stale and unrelated releases, and the stale state clearing after a new `claim()`
- the stacker-reset scenario using the motion team's `Stacker`
- a stress test with 6 stackers and a polling thread, checking that two stackers are never on the lift at once

`src/stacker.cpp` compiles and works unchanged. I didn't mark `release()` `[[nodiscard]]`, because `Stacker` ignores its result and would get a warning.

## Decisions the ticket doesn't settle
1. **A holder's repeat `claim()` doesn't restart the lease.** Only a grant or `heartbeat()` does, so a controller that keeps claiming can't keep the lift without heartbeats.
2. **When the lift changes hands, the new holder stops counting in `waiting()` at once.** `holder()` and `waiting()` change together, even if that thread hasn't woken up yet.
3. **A stale release is reported every time,** not just once, until that stacker calls `claim()` again. A release by a stacker that simply never held the lift returns `false` with no fault.
4. **`LIFT_STALE_RELEASE` is raised even if the same stacker happens to be in the queue.** For example, a thread still running after its lease expired calls `release()` while that stacker's restarted controller is already waiting in `claim()`.
5. **Rollout risk:** until the motion team adds heartbeats, any transfer longer than the lease (2 s by default) will be taken away and reported as `LIFT_LEASE_EXPIRED`. The following `release()` will then raise `LIFT_STALE_RELEASE`. Check transfer times before deploying, or start with a longer lease.
6. **Not handled:**
   - a zero or negative lease is accepted as is, not rejected
   - two threads claiming with the same stacker ID are each queued separately
   - destroying the arbiter while stackers are blocked is still undefined behaviour

I deleted the sanitizer build folders. The normal `build/` folder is still there and untracked, since the repo has no `.gitignore`.