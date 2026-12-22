All the LINK-302 behavior is implemented and covers the four field reports. The code builds, and the existing test and my new ones pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. No files owned by other teams changed.

**What changed**
- **Server** (`command_server.{hpp,cpp}`): it now keeps sessions, memory numbers, kept results and idle expiry, and rebuilds them from the journal after a restart. It runs a command or sends a result only once the records behind it are safe.
- **Client** (`command_client.{hpp,cpp}`): it waits for `Welcome` before sending commands, and finishes commands the machine may have forgotten as `kUnknown`. It sends in order even if `send()` calls back into it, computes `acked`, and backs off from 100 ms to 5 s when reconnecting.
- **Tests**: `test_server.cpp` and `test_client.cpp` test specific behaviors. `test_random.cpp` mixes dropped connections, late disconnects, slow journal writes and restarts, and checks that no command runs twice and every callback fires once. I also ran it with 20,000 seeds. `support.hpp` holds the shared fakes.

**Decisions the ticket doesn't settle**
1. **Which connection is "newest":** I assumed connection numbers increase while the program runs, so a late `Hello` on a lower number is ignored. `ports.hpp` only promises a *new* number, so **please confirm this with the platform team**. If numbers can go down, a real reconnect would be ignored.
2. **Refusals for a brand-new session:** a `Refused` is held until the session's record is safe, and sent after the `Welcome`.
3. **Records read after a restart:** I treat whatever `read()` returns as permanently safe.
4. **Changing `window` between restarts:** drops aren't journaled, but recalculated on restart with the current value. A larger window can bring back results that had been dropped, and a smaller one drops more.
5. **Repeated or unexpected messages:** the client ignores a second `Welcome` on a connection, and a `Result` or `Refused` for a command that isn't pending.
6. **Bad journal data:** there's no format version or checksum. A truncated or inconsistent record makes the constructor throw rather than guess.

**One thing to plan for:** the journal grows forever, because the `Journal` interface has no way to remove records. Startup will get slower over time, and a restart brings back every session ever seen until each times out again. The ticket allows that, but fixing it needs a compaction or truncate operation from the platform team.