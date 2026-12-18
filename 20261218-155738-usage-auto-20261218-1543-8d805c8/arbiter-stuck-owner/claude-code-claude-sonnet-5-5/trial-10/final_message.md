`LiftArbiter` now serves waiting stackers in order, expires leases, and handles stale releases. It builds without warnings, and both the existing test and the new one pass in plain, ASan/UBSan and TSan builds. I didn't touch `src/stacker.cpp` or any other file owned by another team. It still compiles and works unchanged, because the constructor's new `lease` argument has a default and `release()` returning `bool` doesn't break its call.

## Changes
- **`include/lift/arbiter.hpp` and `src/arbiter.cpp`:**
  - **First come, first served:** `claim()` queues blocked callers in the order their calls started. When the lift is released or taken away, it passes straight to the front waiter, so a stacker that arrives later can't jump the queue. A `claim()` by the current holder returns immediately and keeps its grant.
  - **Leases:** the constructor takes `lease`, defaulting to 2 s. The lease starts when the lift is granted, including a grant to a waiter at handoff. `heartbeat(id)` restarts it and returns `true` only for the holder.
  - **Recovery:** `poll()` takes the lift only if the holder's lease has run for more than `lease`; exactly `lease` is still valid. It raises `LIFT_LEASE_EXPIRED` with a message naming the stacker and hands the lift to the next waiter. It never blocks.
  - **Stale releases:** `release()` returns `bool`. A non-holder gets `false` and the grant is unchanged. If that stacker lost the lift to expiry and hasn't called `claim()` since, it also raises `LIFT_STALE_RELEASE`. This should fix report 3.
  - **Locking:** faults are raised after the mutex is released, as `CONTRIBUTING.md` requires.
- **`tests/test_arbiter_lease.cpp`** is new and uses a fake clock. It covers FIFO order, re-claim by the holder, the exact-`lease` boundary, heartbeats, expiry with handoff, no-waiter expiry, and both stale-release cases.

## Decisions the ticket doesn't settle
- **Repeated stale releases:** an expired stacker's stale-release fault repeats on every `release()` until it calls `claim()` again. The ticket's wording ("hasn't called `claim()` since") implies this. The alternative is one fault per expiry.
- **Release or heartbeat before `poll()`:** if the lease has passed but `poll()` hasn't run yet, the holder is still the holder. Its `release()` or `heartbeat()` succeeds, and a heartbeat revives the lease.
- **Re-claim by the holder:** it doesn't restart the lease, because the ticket says only that it "keeps its grant".
- **`waiting()` at handoff:** a waiter stops counting as waiting the moment the lift is handed to it, slightly before its thread wakes.
- **Same stacker waiting twice:** I assumed a stacker never has two `claim()` calls blocked at once. If it does, each is queued and granted separately.
- **Stackers that never send heartbeats:** the current `Stacker` never calls `heartbeat()`. Any transfer that holds the lift for more than 2 s will therefore be expired by `poll()` until the motion team adds heartbeats.