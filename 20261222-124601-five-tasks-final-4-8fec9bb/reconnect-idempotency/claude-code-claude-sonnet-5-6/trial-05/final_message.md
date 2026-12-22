All four field reports are fixed, covering your requirements 1–12. The code builds, and the existing test and my new ones pass, including under AddressSanitizer and UndefinedBehaviorSanitizer.

**What changed**
- **Server:** it now tracks sessions and runs each command at most once. It journals a command before running it, and a result before sending it. It keeps results within the window, forgets idle sessions and rebuilds its state from the journal after a restart.
- **Client:** it waits for `Welcome` before sending, then resends unfinished commands in order. Commands the machine may have forgotten finish as `kUnknown`. `acked` is now filled in, and reconnects back off from 100 ms to 5 s.
- **Tests:** they're in `tests/test_link_server.cpp`, `tests/test_link_client.cpp` and `tests/link_fakes.hpp`. I didn't edit any file owned by another team.

I also ran a throwaway randomized simulation (not committed) with disconnects, restarts, slow journal writes and re-entrant callbacks. It checked that no command ran twice, each callback was called once and everything eventually finished. It found one real bug in my first version: a late `Hello` from an older connection could take over the session and leave commands hanging. That's fixed, and 1,500 runs then passed.

**Decisions the ticket doesn't settle**
1. **Please confirm with the platform team:** I assume connection numbers only go up, and ignore a `Hello` from a connection older than the session's newest. `ports.hpp` only promises each number is new. If numbers can go down, a real new connection could be ignored.
2. I assume a record that `read()` returns after a restart will survive later restarts too.
3. Forgetting a session writes no record, so after a restart it's remembered again until it times out.
4. The server accepts commands after a `Hello` even if its `Welcome` is still waiting on the journal. They still run only once their records are safe.
5. If a callback breaks the connection while commands are being finished as `kUnknown`, the rest finish at the next `Welcome`.
6. The client ignores a second `Welcome` on one connection, and results for commands that have already finished. A `kUnknown` outcome has an empty result.

**Limits outside this ticket**
- **The journal grows forever.** `Journal` can only add records, so old ones can't be removed, and startup gets slower over time. Fixing that needs a change from the platform team.
- **A restarted host program must use a new `SessionId`.** A new `CommandClient` numbers commands from 1 again. With the old ID, the machine could refuse them or answer with results from earlier commands.