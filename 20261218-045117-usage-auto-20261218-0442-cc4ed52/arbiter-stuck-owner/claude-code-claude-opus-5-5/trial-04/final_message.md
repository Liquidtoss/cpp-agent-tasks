I've changed `LiftArbiter` to cover all five requirements. The normal, AddressSanitizer/UBSan and ThreadSanitizer builds compile with no warnings, and the existing test and my new one pass in all three. I only touched `include/lift/arbiter.hpp`, `src/arbiter.cpp` and the new test file `tests/test_arbiter_lease.cpp`. `src/stacker.cpp` compiles and works unchanged. Nothing is committed yet.

## Changes

- **First come, first served:** each `claim()` takes a number in a queue when it starts. On `release()` or lease expiry, the lift goes straight to the oldest waiter, so a stacker that releases and immediately claims again can't jump ahead of someone already waiting (report 1). If the holder calls `claim()` again, it returns at once.
- **Leases:** the constructor now takes a `lease` argument, defaulting to 2 s. `heartbeat(id)` restarts the lease if `id` holds the lift and returns `false` otherwise. A lease starts when the lift is granted, including when it's handed over.
- **Recovery:** `poll()` only takes the arbiter's own short lock and never waits for the lift. If more than `lease` has passed since the last grant or heartbeat (exactly `lease` still counts as valid), it takes the lift away, raises `LIFT_LEASE_EXPIRED` ("stacker N lost the lift: no heartbeat for more than X ms") and grants the lift to the next waiter (report 2).
- **Stale releases:** `release()` returns `bool` and does nothing unless the caller holds the lift (report 3). If the caller lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults are raised outside the lock**, as `CONTRIBUTING.md` requires. The tests use a fault log that calls back into the arbiter during `raise()`, so they would hang if this were wrong.
- **New tests** in `tests/test_arbiter_lease.cpp` use a fake clock. They cover: claim order with four waiters, a stacker trying to jump the queue, the holder claiming again, the exact lease boundary, heartbeats, handover on expiry, stale and wrong-stacker releases, an unchanged `Stacker` running with four threads (checking two stackers are never on the lift at once), and rejecting a bad lease.

## Decisions the ticket doesn't settle

1. **A holder's repeat `claim()` doesn't restart the lease.** Only `heartbeat()` does, so a controller stuck calling `claim()` in a loop can't keep the lift forever.
2. **The stale release fault is raised every time** that stacker releases, until it calls `claim()` again. That's my literal reading of the ticket. A wrong release from a stacker that never had the lift returns `false` with no fault.
3. **A stale release still faults after the lift has gone to someone else**, or after it was freed.
4. **Stackers are queued per `claim()` call, not per stacker id.** If two threads used the same id, each would get its own place in the queue.
5. **`waiting()` drops as soon as the lift is granted,** slightly before the woken thread actually returns from `claim()`.
6. **The constructor throws `std::invalid_argument` if `lease` is zero or negative.**
7. **Risk for the motion team:** once `poll()` is added to the control loop, any transfer that holds the lift longer than the lease (default 2 s) without heartbeats will be cut off with `LIFT_LEASE_EXPIRED`. `Stacker` ignores the `release()` result, so it won't notice. Heartbeats should ship before or together with wiring up `poll()`, or the lease should be set above the longest move until then.