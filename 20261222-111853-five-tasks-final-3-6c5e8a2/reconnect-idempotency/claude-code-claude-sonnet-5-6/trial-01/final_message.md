LINK-302 is implemented on both sides, and all four reported problems are addressed. The code builds and all tests pass, including the existing one, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team, and nothing is committed.

**Changes**
- **`CommandServer`** now meets requirements 1–6: sessions, at-most-once execution, kept results, forgetting and restarts. A command runs only after its journal record is safe, and a result is sent only after it is safe.
- **`CommandClient`** now meets requirements 7–12: it waits for `Welcome`, resends unfinished commands in order, reports forgotten ones as `kUnknown`, sends `acked`, and backs off when reconnecting.
- **Tests:** I added `test_server.cpp`, `test_client.cpp` and a randomized `test_link_faults.cpp` (500 repeatable runs with disconnects, restarts and slow disk and machine), plus shared fakes in `tests/support.hpp`.

**Decisions the ticket doesn't settle**
1. **"Newest connection" means the highest `ConnectionId`.** This way a `Hello` that arrives late from an old connection can't take the session back. It assumes the numbers only go up, which `ports.hpp` doesn't actually promise, so please confirm that with the platform team.
2. **Commands before the `Welcome`:** if one arrives after `Hello` while the session record isn't safe yet, a new command is accepted. One that would be `Refused` gets no answer, because the server might not remember the session after a restart. The real client never sends this early.
3. **Journal records:** anything `read()` returns after a restart is treated as safe.
4. **Forgetting timer:** it starts when the connection is lost or the last running command finishes, whichever is later.
5. **Repeated or unexpected messages:** a second `Hello` on the same connection gets another `Welcome`. The client ignores a `Result` or `Refused` for a command that isn't pending.
6. **Forgotten commands:** if the connection drops while the client is reporting them as `kUnknown`, it still reports the rest right away.

**Limits to know about**
- **The journal grows forever.** The `Journal` interface can only add records, so compacting it would need a change from the platform team. Startup time grows with it.
- **Very late messages:** if an old connection delivers its messages after the session has been forgotten (more than 60 s by default), a command could run again. The ticket only guarantees at-most-once while the session is remembered, but with trays at stake, check that the network can't delay messages that long.