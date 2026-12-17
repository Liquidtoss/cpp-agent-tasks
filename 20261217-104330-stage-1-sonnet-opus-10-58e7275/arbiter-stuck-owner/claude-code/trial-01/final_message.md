I've reworked `LiftArbiter` to fix all three field reports. It builds with no warnings and both tests pass in the normal build and under AddressSanitizer and ThreadSanitizer. I didn't touch any file owned by another team, and I haven't committed anything.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` takes a ticket and joins a queue. When the lift is released or a lease expires, it goes straight to the stacker at the front of the queue, and each blocked stacker waits until its own ticket is granted. A stacker that releases and immediately claims again can no longer jump ahead of one already waiting. A `claim()` by the current holder returns at once.
- **Leases:** the constructor takes a new `lease` argument (default 2 s). The lease starts when the lift is granted, and `heartbeat(id)` restarts it if `id` holds the lift.
- **Recovery (report 2):** `poll()` takes the lift away once more than `lease` has passed. Exactly `lease` still counts as valid. It then grants the lift to the next waiting stacker and raises `LIFT_LEASE_EXPIRED` naming the stacker. It only takes the mutex briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` now returns `bool` and does nothing unless the caller holds the lift. If the caller lost the lift through lease expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.
- Both faults are raised after the lock is released, as `CONTRIBUTING.md` requires.

**`tests/test_arbiter_lease.cpp` (new)** covers:
- the order stackers are served in, and that a stacker can't jump the queue
- a repeat claim by the holder
- heartbeats
- the exact lease boundary
- an expired lease passing the lift to the next stacker, with the fault code and message checked
- stale releases, including that the fault is raised only once
- releases by a stacker that doesn't hold the lift
- a new `claim()` clearing the stale state
- three real `Stacker`s under contention

The test's fault log calls back into the arbiter, as the real one may, to check that this doesn't deadlock.

## Decisions the ticket doesn't settle

1. **The motion team needs to add heartbeats before this ships.** `Stacker::transfer_tray` still compiles and works unchanged, but it never sends heartbeats. Any tray move longer than 2 s will now lose the lift partway through and raise a fault. They need to add heartbeats first, or the machine needs a longer lease until then.
2. **A repeat `claim()` by the holder doesn't restart the lease.** I read "keeps its grant" as keeping the original lease as well; only `heartbeat()` extends it.
3. **The stale-release fault is raised once.** After it fires, a further `release()` from the same stacker returns `false` quietly. Any new `claim()` by that stacker also clears the stale state.
4. **A release from a stacker that never held the lift** returns `false` with no fault. The ticket only asks for a fault in the expiry case.
5. **`waiting()` excludes a stacker that has been granted the lift but whose thread hasn't woken yet.** `holder()` already reports that stacker, so it isn't counted twice.
6. **The same ID calling `claim()` from two threads at once** isn't specially handled. Both calls queue as separate claims.
7. **Fault messages** read "stacker N held the lift past its lease; the lift was taken away" and "stacker N released the lift after its lease had expired". You may want to reword them for the operator console.