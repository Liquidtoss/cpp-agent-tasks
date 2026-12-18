I've changed `LiftArbiter` to grant the lift first come, first served, to use leases with `heartbeat()` and `poll()`, and to reject stale releases. It builds and both tests pass in the normal, address-sanitizer and thread-sanitizer builds, and the new test also passed 150 times in a row in the normal and thread-sanitizer builds. Nothing is committed.

## What changed
- **Files:** `include/lift/arbiter.hpp`, `src/arbiter.cpp`, and a new test file `tests/test_arbiter_lease.cpp`. I didn't touch any file `CONTRIBUTING.md` lists as owned by another team. `src/stacker.cpp` compiles unchanged and ignores the new `bool` that `release()` returns.
- **Queue order:** each `claim()` gets a ticket and joins a queue. When the lift is released or a lease expires, it goes straight to the stacker at the front of the queue. Because the lift is never left free while someone is waiting, a newly arriving stacker can't jump ahead. This fixes report 1.
- **Leases:** the constructor takes a lease length (default 2 s). A lease starts when the lift is granted and `heartbeat()` restarts it. `poll()` takes the lift away when more than `lease` has passed (exactly `lease` is still valid), raises `LIFT_LEASE_EXPIRED` naming the stacker (and the next holder, if any), and hands the lift on. `poll()` only takes the internal lock briefly and never waits for the lift. This fixes report 2.
- **Stale releases:** `release()` returns `bool` and leaves the grant alone when the caller doesn't hold the lift. The arbiter remembers which stackers lost the lift through expiry until they call `claim()` again. A release from one of them raises `LIFT_STALE_RELEASE`. This fixes report 3.
- **Faults:** both faults are raised after the lock is released. The test's fault log calls back into the arbiter from `raise()` to check that this doesn't deadlock.

**A bug the tests caught in my first version:** if a waiting stacker was granted the lift and its lease ran out before its thread woke up, that `claim()` never returned. The new test hung almost every run because of this. The fix tracks the highest ticket granted so far, which only goes up, and a waiter returns once its ticket has been reached.

## Tests added
`tests/test_arbiter_lease.cpp` uses a manual clock to cover:
- waiters getting the lift in the order they called `claim()`, and late arrivals not jumping the queue;
- a holder calling `claim()` again;
- releases by a stacker that doesn't hold the lift, and double releases;
- heartbeats, and the exact lease boundary;
- expiry handing the lift to the next waiter, and the new holder's lease starting when it gets the lift;
- a stale release raising its fault, and no fault once that stacker has claimed again;
- several expiries in a row with waiters queued;
- four `Stacker`s running unchanged under contention.

## Decisions the ticket doesn't settle
1. **The motion team needs heartbeats before `poll()` goes live.** `Stacker` doesn't call `heartbeat()` yet, so once the control loop calls `poll()`, any move longer than the lease (2 s by default) will lose the lift partway through. They should add heartbeats first, or the lease should be set longer than the slowest move until they do.
2. **`claim()` by the holder doesn't restart its lease.** I read "keeps its grant" as leaving the lease untouched; only `heartbeat()` restarts it.
3. **A granted stacker can find its lease already expired.** If its lease runs out before its thread wakes, `claim()` still returns. Its `heartbeat()` and `release()` then return `false`, and the `release()` raises `LIFT_STALE_RELEASE`. Re-queuing it instead would have hidden the expiry.
4. **When the stale-release fault fires.** Only for stackers that lost the lift through expiry. Other releases by a non-holder, such as a double release, just return `false` with no fault.
5. **One lost lease is remembered per stacker.** Stale-release tracking is a set of stacker IDs, not a record of each lost grant.
6. **Untested case:** a stacker calling `claim()` from two threads at once gets two queue places. Nothing prevents this and it isn't tested.
7. **Fault message wording** is my own, for example "stacker 11 did not renew its lift lease; lift taken away and granted to stacker 12".