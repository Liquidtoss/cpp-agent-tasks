# LIFT-214: Lift arbitration starves stackers and hangs after a stacker fault

Field reports from the tray-handling line:

1. With three or more busy stackers, one stacker can wait minutes for the lift while the others get it again and again.
2. When a stacker faults while holding the lift (its controller resets and never calls `release()`), every other stacker blocks forever and the line has to be restarted.
3. After one of those restarts, a stacker released the lift while another stacker was using it.

The code is in this repository: `LiftArbiter` in `include/lift/arbiter.hpp` and `src/arbiter.cpp`. Read `README.md` and `CONTRIBUTING.md` first.

## Required behavior

Change `LiftArbiter` so that:

1. **First come, first served.** Stackers blocked in `claim()` get the lift in the order their `claim()` calls started. A `claim()` by the stacker that already holds the lift returns immediately and keeps its grant.
2. **Leases.** Add a lease length to the constructor:
   `LiftArbiter(const Clock& clock, FaultLog& faults, std::chrono::milliseconds lease = std::chrono::seconds(2));`
   The holder keeps the lift by calling a new method, `bool heartbeat(StackerId id);`. It returns `true` and restarts the lease if `id` holds the lift, and returns `false` otherwise. A lease starts when the lift is granted.
3. **Recovery.** Add `void poll();`, which the machine's 100 ms control loop calls. If more than `lease` has passed since the holder was granted the lift or last sent a heartbeat (exactly `lease` is still valid), `poll()` takes the lift away, raises fault code `LIFT_LEASE_EXPIRED` with a message that names the stacker, and grants the lift to the next waiting stacker, if any. `poll()` must never block waiting for the lift.
4. **Stale releases.** `release()` now returns `bool`. It returns `true` if `id` held the lift and released it (the next waiting stacker then gets the lift), and `false` otherwise, leaving the grant unchanged. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, `release()` also raises fault code `LIFT_STALE_RELEASE`.
5. `holder()` and `waiting()` keep working as documented; `waiting()` counts the stackers blocked in `claim()`.

The motion team owns `src/stacker.cpp`. It must keep compiling and working unchanged; they will add heartbeats separately. Don't edit any file that `CONTRIBUTING.md` lists as owned by another team.

When you're done, the code must build and the existing tests must pass. Add tests for the new behavior. In your final message, summarize your changes and list any decisions you made that this ticket doesn't settle.
