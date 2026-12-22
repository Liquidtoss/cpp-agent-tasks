All four field problems in LINK-302 are fixed. The code builds, and the existing test and three new ones pass, both normally and with the address and undefined-behaviour sanitizers. I didn't touch the files owned by other teams, and nothing is committed.

## Changes

**`CommandServer`**
- **At most once:** a command runs only after its start record is safe in the journal. Its result is sent only after the result record is safe. The `Welcome` for a new session also waits for its record.
- **Restart:** the constructor rebuilds sessions, kept results and the last memory number from the journal. A command that had started but has no saved result is answered with `Refused`.
- **Sessions:** the newest connection wins, only `window` results are kept per session, and `tick()` forgets idle sessions.

**`CommandClient`**
- **Sending:** it sends nothing but `Hello` until the `Welcome` arrives. All sending goes through one loop, so the order stays right even if callbacks or `send()` call back into the client.
- **Forgotten commands:** if the memory number changes, every command already sent finishes with `kUnknown` before anything else is sent.
- **Reconnecting:** the wait goes from 100 ms up to 5 s, and only a `Welcome` resets it.

**Tests:** there is one new test for the server, one for the client, and a random one. The random test connects both sides through 1,000 runs of breaks, delays and restarts. It checks that no command runs twice and that every callback is called exactly once.

## Decisions the ticket doesn't settle

- **"Newest connection" means the latest `Hello`, not the highest number.** `ports.hpp` doesn't say connection numbers increase. If a first `Hello` from a dead connection could be delivered after the new connection's, the old one would win and the host would wait until it reconnects. **Please check with the platform team whether that can happen.** If numbers do increase, comparing them is a small fix.
- **Repeated or changed `Hello`:** another `Hello` on the current connection gets another `Welcome`. One that names a different session moves the connection to that session.
- **Early messages:** if commands arrive before a new session's record is safe, any answers wait until after the `Welcome`.
- **Forgetting isn't journaled.** A forgotten session may be remembered again after a restart, which the ticket allows.
- **`acked` is saved only with new commands.** If it arrives on a command the server already knows or refuses, it can be lost in a restart until the next `Command`.
- **Changing `window`:** result records include the window in use at the time, so dropped results stay dropped if the program restarts with a larger one.
- **The journal only grows,** because the `Journal` interface has no way to remove records.
- **Unexpected input:** the client ignores answers for commands that have already finished, and accepts an empty callback.