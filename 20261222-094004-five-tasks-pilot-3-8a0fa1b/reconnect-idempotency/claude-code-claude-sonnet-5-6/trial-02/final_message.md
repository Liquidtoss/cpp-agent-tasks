LINK-302 is implemented in both `CommandServer` and `CommandClient`. The build passes, and all tests pass normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team.

**The four reports**
- **Tray moved twice:** the server now remembers each session's commands. A repeated command gets the stored answer, or waits for the running one to finish.
- **Commands that never finish:** a result goes to the session's current connection. The client also resends unfinished commands after `Welcome`.
- **Reconnect storm:** the client now backs off from 100 ms, doubling up to 5 s.
- **Forgotten after a restart:** the server journals sessions, command starts and results. It runs, welcomes or replies only once the record that justifies it is safe.

**Tests**
- I added `test_server.cpp`, `test_client.cpp` and `test_random.cpp`, with shared fakes in `tests/support.hpp`.
- The random test runs 3000 scenarios with broken connections, restarts and a slow journal. It checks that no command runs twice and every callback fires exactly once.
- To check that it can catch real bugs, I broke the server in three ways, and it failed each time.

**One thing to confirm with the platform team**
I treat the connection that sent the latest `Hello` as the newest, because `ports.hpp` doesn't say connection numbers increase. So if an old connection's first `Hello` arrived *after* the new connection's, the old one would take the session, and the host could wait indefinitely. If numbers always increase, ignoring a `Hello` from a lower number closes this gap.

**Other decisions the ticket doesn't settle**
- **Replaced connections:** everything from them is ignored, including a later `Hello` for another session.
- **Repeated `Hello`:** on the same connection it gets another `Welcome`. A `Hello` for a different session moves the connection to that session.
- **Refusals and the journal:** refusing a never-seen command because of a new `acked` first writes a small `acked` record, so the reply can be delayed.
- **A case our client never produces:** if a command the server already knows arrives with an `acked` covering itself, it is refused without writing a record. After a restart, it could get its old result instead, but it still wouldn't run again.
- **Commands lost in a restart:** they don't count toward the window, and are kept until `acked` passes them.
- **Journal growth:** forgetting a session writes nothing, and `Journal` has no way to remove records. The journal therefore grows without limit, and startup reads all of it. Forgotten sessions come back on restart until they time out again, which the ticket allows.
- **Changing `window`:** restarting with a different value applies the new one to the old records too. A larger one can bring dropped results back.
- **Stray messages:** the client ignores a second `Welcome` on a connection, and answers for commands that are finished or were never sent. `kUnknown` outcomes have an empty `result`.