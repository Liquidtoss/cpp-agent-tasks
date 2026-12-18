I've changed `LiftArbiter` to cover all five requirements, and the build and both tests pass in the normal, address-sanitizer and thread-sanitizer builds. I only edited `include/lift/arbiter.hpp` and `src/arbiter.cpp`, and added one new test file. `stacker.cpp` and the other teams' files are untouched; `stacker.cpp` compiles unchanged and simply ignores the new return value from `release()`.

## Changes

- **First come, first served (field report 1).** Each blocked `claim()` takes a numbered place in a queue. On release, the lift goes straight to the stacker at the front of that queue, so a stacker that releases and immediately claims again can't get it back ahead of someone already waiting. A `claim()` from the current holder returns immediately and keeps its grant.
- **Leases and recovery (field report 2).** The constructor takes the lease length (default 2 s), and a lease starts whenever the lift is granted. `heartbeat(id)` restarts the lease if `id` holds the lift. `poll()` checks the lease without ever waiting for the lift; if more than `lease` has passed, it takes the lift away, hands it to the next waiting stacker (or leaves it free) and raises `LIFT_LEASE_EXPIRED` naming the stacker.
- **Stale releases (field report 3).** `release()` returns `bool` and only releases if `id` actually holds the lift. Otherwise it returns `false` and changes nothing. If that stacker lost the lift through lease expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. The test's fault log calls back into the arbiter to check this.
- `waiting()` now reports the length of the queue.

## Tests

The new file `tests/test_arbiter_lease.cpp` uses a fake clock to cover:
- strict first-come order with four waiters, and no overtaking by a stacker that re-claims;
- a re-claim by the holder not blocking and not restarting the lease;
- `heartbeat()` returning true and false correctly;
- the boundary: exactly `lease` keeps the lift, 1 ms more takes it away;
- the next holder's lease starting when it is granted the lift;
- stale and plain wrong releases;
- report 2 replayed: a stacker blocked in `transfer_tray` gets the lift after the holder dies, and the dead stacker's late `release()` is refused;
- a stress test of 6 stackers × 300 transfers with a busy `poll()` loop, checking that two stackers never hold the lift at once.

## Decisions the ticket doesn't settle

1. **Re-claiming doesn't restart the lease.** A `claim()` by the holder keeps the grant as it is, including its lease timer. Only `heartbeat()` renews.
2. **Stale-release faults repeat.** Every `release()` from an expired stacker raises `LIFT_STALE_RELEASE` until that stacker calls `claim()` again, not just the first one.
3. **No fault for ordinary wrong releases.** A release by a stacker that never lost the lift through expiry (releasing twice, or never having held it) just returns `false`.
4. **Heartbeats are needed before the lift is truly fault-tolerant.** Until the motion team adds them, any transfer longer than the lease (2 s by default) will have its lift taken away mid-move. The stacker's own `release()` then returns `false` and raises `LIFT_STALE_RELEASE`. They need to know this before this ships with the default lease.
5. **A waiting stacker can't withdraw.** If a stacker faults while blocked in `claim()`, it still gets the lift when its turn comes. It then holds it until the lease runs out and `poll()` reclaims it, so the line pauses for one lease but doesn't hang.
6. **One claim per stacker at a time.** I assumed each stacker ID has at most one `claim()` in progress. Two threads claiming with the same ID would both queue and be served separately.

Nothing is committed yet. The `build/` directory from the test run is still in the working tree (it's untracked); I deleted the two sanitizer build directories.