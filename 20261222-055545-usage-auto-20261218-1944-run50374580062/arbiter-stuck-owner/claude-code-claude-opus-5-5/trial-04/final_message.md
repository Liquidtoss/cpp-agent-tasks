I've reworked `LiftArbiter` to cover all three field reports. The normal build passes `ctest` (the existing basic test and my new one), and so do the AddressSanitizer/UBSan and ThreadSanitizer builds. I changed only `include/lift/arbiter.hpp`, `src/arbiter.cpp` and the new test file, and nothing is committed.

## What changed

**First come, first served (report 1).** Each stacker blocked in `claim()` joins a queue. When the lift is freed, it goes straight to the stacker at the front of the queue, and the lift is never left free for others to race for. A stacker arriving late can no longer jump ahead. If the stacker that already holds the lift calls `claim()`, it returns at once.

**Leases and recovery (report 2).** The constructor now takes the lease length (default 2 s). `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else. `poll()` never waits: it takes the lock briefly, and if more than the lease has passed it takes the lift away, raises `LIFT_LEASE_EXPIRED` and hands the lift to the next waiting stacker. Exactly the lease length still counts as valid. The message reads "Stacker N lost the lift: no heartbeat within X ms".

**Stale releases (report 3).** `release()` now returns `bool`. It only frees the lift when the caller actually holds it; otherwise it returns `false` and leaves the grant alone. If the caller lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.

**Faults** are always raised after the lock is released, as `CONTRIBUTING.md` requires. The new test's fault log reads `holder()` and `waiting()` from inside `raise()` to check this.

**Tests** (`tests/test_arbiter_lease.cpp`) cover:
- FIFO order, including a late claimer not jumping the queue
- re-claim by the holder, and releases by a non-holder or a second release
- heartbeat, and the exact lease boundary (passing at exactly the lease, expiring 1 ns later)
- recovery from a faulted holder, and the stale-release fault
- four `Stacker`s under load with a poll thread running, checking that two stackers never hold the lift at once

## Before you deploy

`src/stacker.cpp` doesn't send heartbeats yet. Once the control loop calls `poll()`, any tray move longer than the lease (2 s by default) will have the lift taken away mid-move. Either the motion team adds heartbeats first, or the lift is built with a lease longer than the slowest move until they do.

## Decisions the ticket doesn't settle

1. **Re-claim doesn't renew the lease.** A `claim()` by the holder keeps the grant and leaves its lease unchanged; only `heartbeat()` restarts it.
2. **The stale-release fault is raised once.** The first stale `release()` raises it and clears the mark, so later stale releases just return `false`. A new `claim()` also clears it.
3. **No fault for other wrong releases.** A `release()` by a stacker that never held the lift, or a second release, returns `false` silently.
4. **A lease starts at the handoff**, not when the waiting stacker's thread wakes up.
5. **Same-ID waiters are queued separately.** If two threads with the same ID both wait in `claim()`, each gets its own place in the queue. No such case was specified.
6. **Lease values aren't checked.** A zero or negative lease is accepted as is.

The `build/` directory is untracked and the repository has no `.gitignore` entry for it.