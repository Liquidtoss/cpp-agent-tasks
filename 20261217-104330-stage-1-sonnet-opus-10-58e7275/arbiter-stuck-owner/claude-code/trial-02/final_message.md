`LiftArbiter` now serves waiting stackers in the order they called `claim()`, takes the lift back from a holder whose lease runs out, and refuses releases from stackers that no longer hold it. The build is clean with no warnings. The existing test and the new `tests/test_arbiter_lease.cpp` both pass in the normal, AddressSanitizer and ThreadSanitizer builds. I also ran the new test 15 more times under ThreadSanitizer, with no failures. I edited only `include/lift/arbiter.hpp`, `src/arbiter.cpp` and the new test file; `src/stacker.cpp` compiles unchanged.

**Before the motion team adds heartbeats:** `Stacker::transfer_tray()` never calls `heartbeat()`. Once the control loop calls `poll()`, any transfer longer than the lease (2 s by default) loses the lift partway through its move. The next stacker then gets the lift, and the original stacker's `release()` raises `LIFT_STALE_RELEASE`. Until heartbeats ship, either don't wire `poll()` in or pass a lease longer than the slowest move.

**How the three field reports are addressed**
- **Starvation:** each blocked `claim()` joins a queue, and `release()` or a lease expiry hands the lift directly to the first one in line. A stacker that releases and claims again goes to the back of the line.
- **Hang after a fault:** `poll()` takes the lift away once the lease has run out, raises `LIFT_LEASE_EXPIRED` (the message names the stacker and says who got the lift next) and grants the next waiter. It only holds the internal lock briefly, never waits for the lift, and raises the fault after unlocking.
- **Wrong release after restart:** `release()` by anyone but the holder returns `false` and changes nothing. If that stacker lost the lift to expiry and hasn't claimed since, it also raises `LIFT_STALE_RELEASE`.

**Tests added** (with a fake clock in the tests)
- Five blocked stackers get the lift in claim order.
- Three stackers on real threads take turns, with no expiry faults.
- A holder that claims again doesn't deadlock.
- A lease of exactly the limit is still valid, and one 1 ms longer expires.
- Heartbeats restart the lease, and an expiry is reported only once.
- After an expiry the next waiter gets the lift with a fresh lease, and the stale release leaves that grant alone.
- Releases by a non-holder, a stale stacker, and a stacker that claimed again behave as specified.
- A zero lease is rejected.
- The test fault log calls back into the arbiter, which checks that faults are raised without the lock held.

**Decisions the ticket doesn't settle**
1. **Claiming again doesn't restart the lease.** It just returns, and only `heartbeat()` extends the lease.
2. **Heartbeat after the deadline but before `poll()` counts.** It returns `true` and restarts the lease, because the lift is only taken away in `poll()`.
3. **Every stale release raises a fault.** A stacker stays marked as stale until it calls `claim()` again, so repeated stale releases each raise one.
4. **A plain wrong release raises nothing.** Releasing while not the holder, without having lost the lift to expiry, just returns `false`.
5. **Zero or negative leases are refused.** The constructor throws `std::invalid_argument`.
6. **A free lift with no waiters is taken at once.** The ordering only applies to stackers actually blocked in `claim()`, so a stacker can get the lift twice in a row when nobody else is waiting. My first version of the turn-taking test failed for exactly this reason. Each move now takes 1 ms, and the test allows the counts to differ by up to 2.
7. **Two threads claiming with the same ID queue separately.** The second waits for the first to release, rather than both counting as the holder.
8. **Fault message wording** is my own, for example "stacker 1 lost the lift: lease of 2000 ms expired; lift granted to stacker 2".