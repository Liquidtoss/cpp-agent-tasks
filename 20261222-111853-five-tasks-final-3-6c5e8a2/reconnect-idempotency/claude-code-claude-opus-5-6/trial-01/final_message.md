LINK-302 is done: a command no longer runs twice after a reconnect or a restart, and every command finishes on the host exactly once. The code builds without warnings. All four test programs pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't touch any file owned by another team, and nothing is committed.

## Changes

**`CommandServer`**
- It writes three kinds of journal record: session remembered, command about to run, and command result.
- It sends the `Welcome`, runs the command or sends the result only once that record is safe.
- After a restart, a command that has a start record but no result is answered with `Refused`.

**`CommandClient`**
- All commands are now sent from one place, `pump()`. It first finishes commands lost to a new memory number, then sends the rest in order.
- `pump()` checks the current state again after every callback or send, so calls back into the client can't break the order.
- Reconnecting waits as the ticket describes.

**Tests**
- `test_client_reconnect.cpp` and `test_server_sessions.cpp` test each side alone.
- `test_link_random.cpp` runs both sides through 300 random runs with broken connections, delayed journal writes and machine restarts. It takes about 2.5 s, or 8 s with sanitizers.

## Decisions the ticket doesn't settle

1. **Newest connection:** this means the one whose `Hello` arrived last, because `ports.hpp` doesn't say that connection numbers go up. If an old connection's `Hello` could arrive after the new one's, the old one would take over until it is reported gone.
2. **Repeated `Hello`:** a second `Hello` on a current connection gets another `Welcome`. If it names a different session, the connection moves to that session.
3. **Forgetting isn't written to the journal.** After a restart, forgotten sessions count in `sessions()` again until they time out, which the ticket allows.
4. **The journal only grows.** The `Journal` interface has no way to shorten it, so the platform team may want to add one.
5. **Changing `window`:** results already dropped stay dropped after a restart, even with a larger window. A smaller one takes effect for a session when its next command finishes.
6. **Acked while running:** if the host acknowledges a command that is still running, its result is still sent once and then dropped.
7. **Unreadable journal records** are skipped, not treated as an error.
8. **Unexpected messages on the host:** the client ignores answers for commands it never sent or that have already finished, and any second `Welcome` on a connection.

**Host restarts:** a restarted host program numbers its commands from 1 again. It must use a new session ID, or the machine may answer with the old commands' results.