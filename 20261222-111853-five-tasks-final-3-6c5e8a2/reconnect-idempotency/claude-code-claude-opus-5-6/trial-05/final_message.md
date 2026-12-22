LINK-302 is implemented on both sides. The code builds without warnings, and all four tests pass, both normally and with the sanitizers. I haven't committed anything, and I didn't touch any files owned by other teams.

## Changes
- **`CommandServer`**:
  - It writes to the journal when it starts to remember a session, before it runs a command, and before it sends a result. It acts only once that record is safe.
  - A restart applies those records with the same rules as normal running, so it drops the same results.
  - A command that was running when the program stopped is answered with `Refused`.
- **`CommandClient`**:
  - It waits for `Welcome` before sending any commands, and remembers which memory number each command was last sent under. That decides whether to send it again or finish it with `kUnknown`.
  - A single loop sends all commands, so they stay in order even when the network or a callback calls back during a send.
  - It waits between reconnects as the ticket specifies.
- **Tests**: `test_client.cpp` and `test_server.cpp` cover each side. `test_link_faults.cpp` runs both together through 300 random sequences of broken connections, slow journal writes and restarts. It checks that no command runs twice and that every callback is called exactly once. `tests/fakes.hpp` holds the shared fakes.
- **`README.md`**: I added a short note on the journal.

## Decisions the ticket doesn't settle
- **Newest connection**: this is the one whose `Hello` arrived last, because nothing says connection numbers increase. A replaced connection is ignored completely, even if it sends another `Hello`.
- **`Hello` for a different session on the same connection**: the connection moves to the new session, and the old session no longer has one.
- **Second `Hello` before the session's record is safe**: only one `Welcome` is sent, to the current connection.
- **Forgetting isn't journaled**: after a restart, every session in the journal is remembered again until it times out.
- **Unreadable journal records**: these are skipped.
- **Unexpected messages to the host**: a second `Welcome` on a connection, or an answer to a command that isn't pending or was never sent, is ignored.

## Limits to know about
- **The journal only grows**: the `Journal` interface has no way to shorten it, so startup gets slower over time. Fixing that needs the platform team.
- **Restarting the host program**: if it comes back with the same session ID and starts again at command 1, the machine takes its commands for old ones. It can then answer with old results or `Refused`. The host needs a new session ID each time its program starts.
- **Changing `window` between restarts**: the journal is read with the new value, so different results may be kept than before.