Each command now runs on the machine at most once, across broken connections, late disconnects and restarts of the machine's program. The code builds without warnings, and all four test programs pass, both normally and with the sanitizers. Nothing is committed, and I didn't touch the files owned by other teams.

## Changes
- **`CommandServer`**:
  - It writes to the journal before it acts. `Welcome`, starting a command and sending a result each wait until their record is safe.
  - There are three kinds of record: session remembered, command started and command finished.
  - After a restart, a command that started but has no saved result is answered with `Refused`.
- **`CommandClient`**:
  - It sends commands only after `Welcome`, in number order, and each at most once per connection.
  - It notes the memory number each command was sent under. If the next `Welcome` has a different number, that command finishes with `kUnknown`.
  - The reconnect wait grows from 100 ms to 5 s.
- **Tests**:
  - `test_command_server.cpp` and `test_command_client.cpp` cover the individual rules, including calls that come back in before they return.
  - `test_link_random.cpp` runs both sides through 2,000 random sequences of breaks, delayed disk writes and restarts. It checks that nothing runs twice and every callback comes exactly once.
  - `fakes.hpp` holds the shared test helpers.

## Decisions the ticket doesn't settle
- **Forgetting isn't recorded:** after a restart, a forgotten session is remembered again with its old memory number until it times out again.
- **`acked` is saved with each new command:** a higher `acked` that arrives on a repeated or refused command is not saved, so a restart can lose it.
- **Changing `window` between restarts:** results that were already dropped stay dropped. If the window got smaller, the next finished command drops as many results as needed, not just one.
- **Commands lost in a restart** don't count towards `window`. They are remembered until they are acknowledged.
- **Messages from a replaced connection** are all ignored, even another `Hello`. If one connection sends `Hello` for a second session, it switches to that session.
- **Unexpected messages on the host:** results for finished, unknown or never-sent commands are ignored, and so is a second `Welcome` on one connection.
- **Unreadable journal records** are skipped without an error.

The journal interface has no way to remove records, so **the journal keeps growing** and startup gets slower with it. Fixing that would need a change to `ports.hpp` by the platform team.