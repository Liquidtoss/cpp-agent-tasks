`LiftArbiter` now serves stackers in the order they called `claim()`, uses leases, recovers when a holder faults, and rejects stale releases. It builds without warnings. The existing test and a new one pass in the normal build and in both sanitizer builds (address/undefined and thread). I also ran the new test 50 times under the thread sanitizer with no failures. I only changed `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added `tests/test_arbiter_lease.cpp`. `src/stacker.cpp` compiles and works unchanged.

## Changes

- **First come, first served (report 1):** stackers blocked in `claim()` wait in a queue. When the lift is released or taken away, it goes straight to the first stacker in the queue, so nobody else can grab it in between. If the lift is free, nobody is waiting. A `claim()` by the current holder returns immediately.
- **Leases:** there's a new constructor argument, `lease`, which defaults to 2 s. A lease starts when the lift is granted, including when it is passed to the next waiting stacker. `heartbeat(id)` restarts the lease for the holder and returns `false` for anyone else.
- **Recovery (report 2):** `poll()` only takes the lock briefly and never waits for the lift. If more than `lease` has passed (exactly `lease` is still valid), it takes the lift away, gives it to the next waiting stacker and raises `LIFT_LEASE_EXPIRED`. The message reads "stacker N lost the lift: …".
- **Stale releases (report 3):** `release()` now returns `bool`, and a stacker that doesn't hold the lift can no longer release it. If that stacker lost the lift through lease expiry and hasn't claimed since, `release()` also raises `LIFT_STALE_RELEASE`.
- **Fault locking:** both faults are raised after the lock is released, as `CONTRIBUTING.md` requires. The test's fault log calls `holder()` and `waiting()` from inside `raise()` to check this doesn't deadlock.
- **Tests:** the new test file covers ordering with four waiters and expiry at exactly `lease` vs `lease` + 1 ms. It also covers a faulted holder (the waiting stacker would block forever without recovery), lease timing after a handover, and stale vs. ordinary rejected releases. It uses a fake clock and sleeps only in the test code.

## Decisions the ticket doesn't settle

1. **Claiming again doesn't restart the lease.** When the holder calls `claim()` again, its existing lease keeps running. Only `heartbeat()` restarts it.
2. **What `waiting()` counts.** It counts stackers still in the queue. A stacker that has just been granted the lift but whose thread hasn't woken yet is no longer counted.
3. **The stale-release fault repeats.** Each release from an expired stacker raises `LIFT_STALE_RELEASE`, until that stacker calls `claim()` again. It isn't limited to the first one.
4. **Fault order in `poll()`.** The next stacker gets the lift before `LIFT_LEASE_EXPIRED` is raised, so a waiting stacker isn't held up by the fault log.
5. **Lease values aren't checked.** A zero or negative lease is accepted as given, which means any time at all expires it.
6. **Same ID from several threads.** If a second thread claims with the holder's ID, it returns immediately as if it held the lift, as the ticket specifies. The arbiter can't tell two threads with the same ID apart.
7. **Until heartbeats are added, long moves will lose the lift.** `Stacker::transfer_tray` doesn't send heartbeats yet. Any move longer than the lease will have the lift taken away, raise `LIFT_LEASE_EXPIRED`, and then hit `LIFT_STALE_RELEASE` when the stacker releases. The motion team should know this before the change is deployed, or the lease should be set above the longest move until then.