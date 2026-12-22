The work and checks are done, and I'm writing up the summary now.

All four field reports are addressed in `CommandClient` and `CommandServer`. The code builds without warnings, and the existing test and the new ones pass. They also passed under AddressSanitizer and UndefinedBehaviorSanitizer. I didn't touch the files owned by other teams.

**Changes**
- **Server:** it now tracks sessions and journals each one, plus every command start and result. A command runs only after its start record is safe, and a `Welcome` or new `Result` goes out only after its record is safe. After a restart, a command that was running is answered `Refused`.
- **Client:** it waits for `Welcome` before sending, then resends unfinished commands in order. Commands the machine may have forgotten finish as `kUnknown`. Reconnects back off from 100 ms to 5 s, and `acked` is now filled in.
- **Tests:**
  - `test_server.cpp` and `test_client.cpp` cover the individual rules, using shared fakes in `fakes.hpp`.
  - `test_link_random.cpp` runs 2,000 random schedules with dropped connections and restarts. It checks that no command runs twice and every callback is called exactly once. It fails if I remove either of two key safeguards.

**Decisions the ticket doesn't settle**
1. **Connection numbers only go up.** A late `Hello` from a lower-numbered connection is ignored, so it can't take the session back from a newer one. `ports.hpp` only says each number is new, so please confirm this with the platform team.
2. **Repeated `Hello`:** each one on the current connection gets its own `Welcome`.
3. **Early commands:** a `Command` that arrives after `Hello` but before `Welcome` has been sent is accepted.
4. **Window changes:** the journal doesn't record `window`. Restarting with a different value can change which old results are still kept, but it never makes a command run again.
5. **Callbacks that throw:** the exception passes through, and the client can still send afterwards.

**Limits to know about**
- **Host restarts:** a new `CommandClient` numbers commands from 1 again. If it reuses a `SessionId` the machine still remembers, its new commands get old results or `Refused` and don't run. Each client instance needs a new session ID unless the host saves its state, which this ticket doesn't cover.
- **Journal growth:** `Journal` can only add records, so the file and the startup time grow without limit. Fixing that needs a compaction operation from the platform team.