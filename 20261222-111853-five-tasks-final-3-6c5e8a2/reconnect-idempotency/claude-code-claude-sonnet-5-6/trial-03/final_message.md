All four field reports are addressed. The code builds, and the existing test and my new tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team, and nothing is committed.

**What changed**
- **Commands running twice (reports 1 and 4):** `CommandServer` now keeps sessions, and runs a command only after a record of it is safe in the journal. It reports a result only after that is safe too. After a restart it rebuilds its state from the journal; commands that were running are answered `Refused`.
- **Results that got lost (report 2):** a result goes to the session's current connection, and a resent command gets the stored result. The client waits for `Welcome`, then resends what's unfinished. If the machine may have forgotten a sent command, it finishes as `kUnknown`.
- **Reconnect flood (report 3):** the client now waits 100 ms before reconnecting, doubling up to 5 s.
- **Tests:** `tests/test_server.cpp`, `tests/test_client.cpp` and `tests/test_random_faults.cpp`, with shared fakes in `tests/fakes.hpp`. The random test runs 600 seeds with dropped connections, a slow journal and restarts.

**Please confirm this with the platform team**
I assumed that **connection numbers only go up**. `ports.hpp` only says each connection gets a "new" number.

The random test showed why it matters. A `Hello` from an abandoned connection can arrive after the one from its replacement. Treating it as the newest silenced the live connection, and the host waited forever. The server now ignores a `Hello` numbered lower than the session's newest. If numbers can go down, a real new connection would be ignored, so this needs checking.

**Other decisions the ticket doesn't settle**
- **Journal growth:** the journal grows without limit, because `Journal` only lets you read and append. This probably needs a follow-up with the platform team.
- **Forgotten sessions:** forgetting isn't written to the journal, so a restart brings such a session back until it times out again.
- **Changing `window`:** after a restart, the new value applies to old records too.
- **Unreadable records:** records have no version or checksum, and ones too short to read are skipped.
- **One connection, several `Hello`s:** each repeat gets its own `Welcome`. If a connection switches to another session, the old session loses it, along with any `Welcome` still owed.
- **Stray replies:** the client ignores a `Result` or `Refused` for a command that has already finished.
- **Calls from callbacks:** if `submit()` is called while the client is already sending, the new command goes out after the current send returns.
- **Throwing callbacks:** an exception reaches the caller, and the client keeps working.