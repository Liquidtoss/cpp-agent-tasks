All four field reports are addressed in `CommandClient` and `CommandServer`. The code builds, and `test_link_basic` and the three new test files pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit the files other teams own, and I haven't committed anything.

**What changed**
- **Tray moved twice:** the server tracks each session's commands and never runs one it already knows. A repeat gets the stored result, or `Refused` if the result can't be known. The client finishes a command as `kUnknown`, without resending it, if the machine may have forgotten it.
- **Lost results:** a result goes to whatever connection the session has when the command finishes, and a resent command gets it again.
- **Reconnect storm:** the client waits 100 ms, doubling up to 5 s, and only a `Welcome` resets it.
- **Forgetting on restart:** the server journals each new session, command start and result. It runs or answers only once the record it depends on is safe. A command that was running at a restart is refused, not run again.

**Tests**
- `test_server.cpp` and `test_client.cpp` cover the required behavior.
- `test_random.cpp` runs 500 random sequences of broken connections, late disconnects, restarts and slow journal writes. It checks that no command runs twice and every callback fires exactly once.
- `fakes.hpp` holds the shared test fakes.

**Decisions the ticket doesn't settle**
1. **Newer connection means higher `ConnectionId`.** A late `Hello` from a lower-numbered connection is ignored, so it can't take the session back. `ports.hpp` only promises "a new number", so please confirm with the platform team that numbers increase.
2. **Records read at startup count as safe.** If `read()` could return a record that a second restart then loses, this needs revisiting.
3. **Forgetting isn't journaled.** Forgotten sessions come back after a restart, which the ticket allows, and time out again.
4. **The journal grows without limit.** `Journal` has no way to compact it, so this would need a change from the platform team.
5. **Changing `window` between restarts:** the new value applies while reading the journal. A larger one can bring back results that had been dropped.
6. **Commands before `Welcome`:** if the session record isn't safe yet, the server stays silent instead of sending `Refused`. New commands are still accepted. Our client never sends this early.
7. **Repeated `Hello` on one connection:** it gets another `Welcome`, or just one if the session record is still being written.
8. **Failed sends:** a command passed to `send()` counts as sent even if the connection turns out to be down. If the machine then forgets the session, it finishes as `kUnknown`.
9. **Throwing callbacks aren't supported.** An exception from a callback could leave the client unable to send anything further.