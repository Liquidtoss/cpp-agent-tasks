LINK-302 is implemented on both sides. It builds without warnings, and the existing test and the three new ones pass, both normally and with the sanitizers. I haven't committed anything or touched any files owned by other teams.

## Changes

**`CommandServer`**
- It writes to the journal first and acts only once the record is safe. This applies to `Welcome`, running a command, sending a result, and any `Refused` that depends on an `acked` not yet in the journal.
- The constructor rebuilds the sessions from the journal and writes nothing. Commands that were running when the program stopped are answered with `Refused`.
- Each result record also stores the window size. A restart with a different `window` therefore can't bring back a dropped result or run a command that was already refused.

**`CommandClient`**
- It sends commands only after `Welcome`, in order, and at most once per connection.
- If the memory number has changed, it first reports every command sent under the old number as `kUnknown`.
- It waits before reconnecting, from 100 ms up to 5 s.

**Tests**
- `test_server.cpp` and `test_client.cpp` cover the requirements, including calls back into the object.
- `test_link_random.cpp` runs both sides through 300 random scenarios with broken connections, a slow journal, restarts and forgotten sessions. It checks that no command runs twice and that every callback is called exactly once.

## Decisions the ticket doesn't settle

1. **Newest connection:** this is the one whose first `Hello` arrives last, because `ports.hpp` doesn't say that connection numbers go up. If an old connection's first `Hello` can arrive after the new connection's, the old one would win. If the numbers do go up, comparing them would fix that.
2. **A replaced connection** is ignored completely, even if it sends another `Hello`.
3. **Repeated `Hello`:** on the current connection, each one gets its own `Welcome`. A `Hello` for a different session moves the connection to that session.
4. **Refusing an unknown command** can add one journal record, if the `acked` it depends on isn't in the journal yet. Otherwise the command could run after a restart.
5. **Unreadable journal records** make the constructor throw. Skipping one could make a command run twice.
6. **A smaller `window` after a restart** takes effect when the session's next command finishes, which may drop several results at once.
7. **Unexpected messages at the client:** it ignores a second `Welcome` on a connection, and answers to commands it never sent. A second `on_disconnected()` while it is already waiting doesn't restart or lengthen the wait.

## Remaining limits

- **Journal size:** the journal only grows, because its interface has no way to shorten it.
- **Restarted host program:** if it reuses its session ID, it starts again at command 1. The machine may then answer with old results or `Refused`. Fixing that needs a new session ID or saved numbering on the host.