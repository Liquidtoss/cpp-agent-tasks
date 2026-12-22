All 12 requirements are implemented and all four field reports are addressed. The code builds, and the existing test and my new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer.

**Changes**
- **`CommandServer`:**
  - It tracks sessions, and the newest connection replaces the old one.
  - It journals three things: a new memory number, "about to run" (with `acked`) and "done" (with the result). It waits for each to be safe before it acts on it.
  - A repeated command gets nothing yet, the kept result or `Refused`.
  - It rebuilds its state from the journal after a restart, and forgets idle sessions.
- **`CommandClient`:**
  - It sends commands only after `Welcome`, once per connection and in number order.
  - It reports `kUnknown` when the machine's memory number has changed.
  - It fills in `acked` and waits 100 ms to 5 s between reconnects.
- **Tests:** the new `tests/test_link_recovery.cpp` has targeted tests and 2000 randomized runs with dropped links, late disconnects, restarts and a slow journal. The randomized runs check that no command runs twice and every callback fires exactly once.

I didn't edit any files owned by other teams, and the existing public calls still compile unchanged.

**Decisions the ticket doesn't settle**
1. **"Newest connection"** means the one whose `Hello` arrived last, not the one with the highest number, because `ports.hpp` doesn't say numbers increase. A replaced connection stays ignored even if it says `Hello` again.
   - **Risk:** if an old connection's first `Hello` arrived after the new connection's, the old one would win, and the host would get no answers until its connection broke. If connection numbers always increase, it's worth comparing them instead; ask the platform team.
2. **A result written but not yet confirmed safe when the program stops:** if the record is there after the restart, the command counts as finished and the result is sent again, not `Refused`. The server can't tell whether it had been confirmed.
3. **Changing `window` between restarts:** each "done" record stores the window in force at the time, so a new value doesn't bring back or drop past results during replay.
4. **One connection saying `Hello` for a second session:** it moves to the new session, and any `Welcome` still waiting for the first is dropped.

**Outside this ticket, but worth raising**
- **Host restarts:** a restarted `CommandClient` numbers commands from 1 again. If it reuses its session ID while the machine still remembers it, new commands get old results or `Refused` and don't run. The host should use a new session ID each time it starts, or persist its state.
- **Journal size:** the journal only grows, and each restart reads all of it. `Journal` has no way to compact it, so that would need a change by the platform team.