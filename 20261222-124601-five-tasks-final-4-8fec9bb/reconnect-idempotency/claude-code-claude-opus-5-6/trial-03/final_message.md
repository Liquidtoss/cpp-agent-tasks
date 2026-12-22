`CommandServer` and `CommandClient` now do what LINK-302 asks. The code builds without warnings, and all tests pass, both normally and with the sanitizers on. No files owned by other teams were changed, and nothing is committed.

## Changes
- **Server:** it writes a journal record when it starts remembering a session, starts a command, finishes a command or forgets a session. It sends a `Welcome`, runs a command or sends a `Result` only once the matching record is safe. After a restart it rebuilds its state from those records. A command that was running when the program stopped is answered with `Refused`.
- **Client:** it waits for `Welcome` before sending any commands, then sends the unfinished ones in order. Each command remembers which memory number it was sent under, so it finishes with `kUnknown` if the machine may have forgotten it. Reconnecting waits 100 ms, doubling up to 5 s.
- **Tests:** `test_link_server.cpp` and `test_link_client.cpp` cover each requirement, including calls back into the object. `test_link_random.cpp` runs both sides through 300 random scenarios with breaks, restarts and delays. I also ran 20,000 scenarios once, with no failures.

## Decisions the ticket doesn't settle
1. **Which connection is newest – please check this with the platform team.** `ports.hpp` doesn't say that connection numbers go up, so the last `Hello` to arrive wins. If an old connection's first `Hello` arrives after the new connection's, the old one takes the session. The host then hangs until its connection breaks. If the numbers always go up, comparing them would fix this.
2. **Unreadable journal record:** the constructor throws `std::runtime_error`, because skipping the record could run a command twice.
3. **Changed `window` after a restart:** results that were already dropped stay dropped. If the new window is smaller, the server drops all the extra results the next time a command finishes.
4. **`Hello` for a different session on a connection in use:** the connection moves to the new session, and the old session counts as disconnected.
5. **Repeated `Hello` on the current connection:** each one gets its own `Welcome`.
6. **Unexpected messages at the client:** it ignores a second `Welcome` on the same connection, and answers for commands that are already finished or were never sent.

## Limits
- **Journal size:** it only ever grows, because the `Journal` interface can't remove records.
- **Host program restarts:** a restarted host needs a new session number. The client starts again at command 1, which the machine would take for the old command 1.