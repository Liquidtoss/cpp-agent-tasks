I've changed `LiftArbiter` to meet all five requirements. The normal build, the AddressSanitizer build and the ThreadSanitizer build all compile and pass both tests. I also ran the new test 20 more times under ThreadSanitizer with no failures. Nothing is committed, and I didn't touch any file `CONTRIBUTING.md` lists as owned by another team.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** stackers blocked in `claim()` wait in a queue. When the lift is freed, it goes straight to the stacker at the front of the queue, so other stackers can't grab it first. A `claim()` by the stacker that already holds the lift returns immediately and keeps its grant.
- **Leases:** the constructor takes a `lease` length (default 2 s). The lease starts when the lift is granted, including when it's handed to a waiting stacker. `heartbeat(id)` restarts the lease and returns `true` only for the holder.
- **Recovery (report 2):** `poll()` only reads the clock and changes state; it never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, gives it to the next waiting stacker, and raises `LIFT_LEASE_EXPIRED` with a message like "stacker 7 lost the lift: no heartbeat within the lease".
- **Stale releases (report 3):** `release()` now returns `bool`. A release from a stacker that doesn't hold the lift returns `false` and doesn't change the grant. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- As `CONTRIBUTING.md` requires, faults are raised only after the lock is released. The test fault log calls `holder()` from inside `raise()` to check this doesn't deadlock.
- `waiting()` now returns the number of stackers in the queue.
- `src/stacker.cpp` compiles unchanged; it simply ignores the new `release()` return value.

**`tests/test_arbiter_lease.cpp` (new)** uses a test clock it advances by hand and a fault log that records each fault. It covers:
- grant order with five waiting stackers
- a repeat claim by the holder
- releases and heartbeats by a stacker that doesn't hold the lift
- the exact-`lease` boundary
- handing the lift to the next stacker after expiry, with the new holder's lease starting at its grant
- stale-release faults, and that they stop once the stacker claims again
- `poll()` not blocking
- four `Stacker`s running 800 transfers with no overlap

## Decisions the ticket doesn't settle
1. **Repeat claim by the holder doesn't restart the lease.** Only `heartbeat()` does, so a stuck controller that keeps calling `claim()` still loses the lift.
2. **A stale release keeps raising `LIFT_STALE_RELEASE`** each time it's repeated, until that stacker calls `claim()` again. That's my reading of "hasn't called `claim()` since".
3. **Other wrong releases raise no fault.** Releasing a free lift, or releasing when the stacker never lost a lease, just returns `false`.
4. **`waiting()` drops as soon as a stacker is granted the lift**, even if its thread hasn't woken up yet, because a granted stacker is no longer counted as waiting.
5. **No special handling for two threads claiming with the same ID.** The second one queues normally and gets the lift after the first releases it.
6. **I didn't mark `release()` `[[nodiscard]]`.** That would make `stacker.cpp` produce warnings.

## For the motion team
`Stacker::transfer_tray` doesn't send heartbeats yet. Until it does, any move that takes longer than the lease (2 s by default) will have the lift taken away mid-move by `poll()`.