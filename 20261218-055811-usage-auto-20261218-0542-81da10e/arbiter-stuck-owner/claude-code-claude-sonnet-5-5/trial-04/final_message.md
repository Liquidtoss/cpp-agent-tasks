`LiftArbiter` now hands out the lift first come, first served and uses leases. The build passes, and so do the existing test and my new `tests/test_arbiter_lease.cpp`. I also ran the suite under ThreadSanitizer, which was clean. I didn't run the AddressSanitizer build. I left `src/stacker.cpp` and the other teams' files untouched, and the unchanged `Stacker` still compiles and works.

**What changed** (`include/lift/arbiter.hpp`, `src/arbiter.cpp`)
- **Ordering:** blocked `claim()` calls wait in a queue and are granted in the order the calls started. The releaser or `poll()` hands the lift directly to the next waiter, so a newly arriving claimer can't jump ahead. A `claim()` by the current holder returns immediately and leaves the lease alone.
- **Leases:** the constructor takes a `lease` argument (default 2 s). A lease starts when the lift is granted, and `heartbeat(id)` restarts it for the holder and returns `false` for anyone else.
- **Recovery:** `poll()` never blocks. If more than `lease` has passed, it takes the lift away, grants it to the next waiter and raises `LIFT_LEASE_EXPIRED` with a message naming the stacker. Exactly `lease` is still valid.
- **Releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift through expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`.
- **Faults:** `raise()` is always called after the lock is dropped, as `CONTRIBUTING.md` requires.

**Decisions the ticket doesn't settle**
- **Repeated stale releases:** a stacker that lost the lift to expiry stays flagged until it calls `claim()` again. Each further `release()` from it raises `LIFT_STALE_RELEASE` again, rather than only the first.
- **Plain bad releases:** a `release()` from a stacker that never held the lift, or a double release, returns `false` with no fault.
- **No grace for the stale `Stacker` flow:** the current `Stacker` never sends heartbeats, so a `move()` that runs longer than the lease (2 s by default) will lose the lift. Its `release()` then returns `false` and raises `LIFT_STALE_RELEASE`. This is intended, but the motion team should know before they add heartbeats.
- **Same stacker queued twice:** two concurrent `claim()` calls from the same id would each get their own queue slot. Nothing prevents this.
- **Reclaim and the lease:** a repeat `claim()` by the holder does not restart its lease. Only `heartbeat()` does.
- **`waiting()`:** it counts only blocked claimers. A holder is not counted.