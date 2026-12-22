All the required behavior is in `LiftArbiter`, but **don't put it on the line until the motion team's heartbeats are in.** `src/stacker.cpp` sends none, so any tray move longer than 2 s loses the lift while the stacker is still moving. `poll()` then grants the lift to the next waiting stacker, so two stackers could be using it at once. That follows from the ticket's rules, and the arbiter can't stop a motion. If you need to ship first, construct the arbiter with a lease longer than the slowest move, at the cost of slower recovery from faults.

**Changes**
- **First come, first served:** waiting stackers are queued, and the lift is handed straight to the next one, so a later `claim()` can't jump ahead.
- **Leases and recovery:** I added the `lease` constructor argument, `heartbeat()` and `poll()`. Faults are raised after the lock is released.
- **Stale releases:** `release()` returns `bool` and ignores anyone who isn't the holder.
- **Tests:** the new tests are in `tests/test_arbiter_lease.cpp`.

The build and both test files passed 100 repeated runs each in the normal, AddressSanitizer/UndefinedBehaviorSanitizer and ThreadSanitizer builds. An earlier ThreadSanitizer run failed because of a data race in my test's fake fault log, which I fixed. I didn't edit any files owned by other teams.

**Decisions the ticket doesn't settle**
1. **Late but not yet polled:** a lease is only revoked by `poll()`. Until then, `heartbeat()` and `release()` from the holder still succeed, even past the deadline.
2. **Repeat `claim()` by the holder:** it doesn't restart the lease. A stacker that resets and claims again can therefore lose the lift soon after, unless it sends a heartbeat.
3. **Revoked before `claim()` returned:** if the lease expires before the waiting thread wakes up, `claim()` doesn't return without the lift. The stacker goes back to the front of the queue, and the expiry fault is still raised.
4. **Two `claim()` calls at once for one stacker:** they share one place in the queue, and `waiting()` counts that stacker once.
5. **Repeated stale releases:** each one raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again.

**One remaining gap:** the arbiter only knows stackers by ID. If a stacker resets, claims the lift again, and a leftover `release()` from before the reset then arrives, it will be accepted. Preventing that would need a token for each grant, which means changing how `Stacker` calls the arbiter.