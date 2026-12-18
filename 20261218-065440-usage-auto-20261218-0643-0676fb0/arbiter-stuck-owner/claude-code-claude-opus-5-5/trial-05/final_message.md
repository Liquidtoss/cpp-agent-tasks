I've changed `LiftArbiter` to fix all three field reports. It builds with no warnings, and both the existing test and the new one pass in the normal build and under the AddressSanitizer and ThreadSanitizer builds. Nothing is committed yet.

## Changes

**`include/lift/arbiter.hpp`, `src/arbiter.cpp`**
- **First come, first served (report 1):** each `claim()` takes a ticket number and joins a queue. When the lift is freed it goes straight to the stacker at the front of the queue, so a newcomer can't grab it in between. A `claim()` by the current holder returns immediately and keeps its grant.
- **Leases:** there's a new constructor parameter `lease` (default 2 s). `heartbeat(id)` restarts the lease and returns `true` only for the holder. The lease starts when the lift is granted.
- **Recovery (report 2):** in `poll()`, if more than `lease` has passed (exactly `lease` still counts as valid), the holder loses the lift, the next waiting stacker gets it (or it becomes free), and `LIFT_LEASE_EXPIRED` is raised naming the stacker. `poll()` only takes the internal lock briefly and never waits for the lift.
- **Stale releases (report 3):** `release()` now returns `bool` and does nothing unless the caller holds the lift. A stacker that lost the lift through expiry and hasn't called `claim()` since also triggers `LIFT_STALE_RELEASE`.
- Faults are always raised after the lock is released, as `CONTRIBUTING.md` requires. `waiting()` returns the number of stackers in the queue.

**`tests/test_arbiter_lease.cpp`** (new file): covers queue order with four waiters, a holder calling `claim()` again, heartbeats, expiry at exactly `lease` and one tick past it (with and without a waiter), fault codes and messages, stale vs. plain wrong releases, and four real `Stacker`s running 800 transfers. The fake fault log calls back into the arbiter, which checks that raising a fault can't deadlock.

No files owned by other teams were touched, and `src/stacker.cpp` compiles unchanged: it ignores the new `bool` result, and I deliberately didn't mark it `[[nodiscard]]` so that file stays warning-free.

## Decisions the ticket doesn't settle
1. **Repeat `claim()` by the holder doesn't extend the lease.** Only a grant or `heartbeat()` restarts it.
2. **The same stacker ID claiming from two threads at once** gets two separate places in the queue; it isn't merged into one. The "returns immediately" rule only applies if the stacker already holds the lift when `claim()` starts.
3. **`LIFT_STALE_RELEASE` is raised on every stale release,** not just the first, until that stacker calls `claim()` again. A wrong release by a stacker that never lost a lease returns `false` with no fault.
4. **Fault message wording** is my own: "stacker N lost the lift: no heartbeat within the lease" and "stacker N released the lift after its lease expired".
5. **The `lease` value isn't checked.** A zero or negative lease makes the lift expire on the first `poll()` after it's granted.
6. **Waking waiters:** every waiter is woken on each handover and only the one whose turn it is proceeds. That's fine for a handful of stackers but not tuned for many.

## Before deploying
- **Long moves will now time out.** `Stacker` doesn't send heartbeats yet, so any move that holds the lift longer than 2 s will lose it at the next `poll()` and raise `LIFT_LEASE_EXPIRED` and then `LIFT_STALE_RELEASE`. The motion team needs to add heartbeats, or the line needs a longer lease, before this goes out.
- **Expiry doesn't stop the old holder.** It only changes who the arbiter says holds the lift; it can't halt a motion that's still running. Something needs to make sure a stacker that comes back after losing the lease stops moving the lift.
- I left the `build/` directory untracked; there's no `.gitignore` yet.