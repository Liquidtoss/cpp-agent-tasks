The duplicate runs, lost results, reconnect storm and forgotten state from LINK-302 are fixed. The code builds without warnings. All four tests, including the existing `test_link_basic`, pass in both the normal and the sanitizer build. I haven't committed anything.

## Changes
- **`CommandServer`**:
  - It now keeps track of each session: its memory number, connection, running commands and kept results.
  - It journals a session before sending `Welcome`, a command before running it, and a result before sending it.
  - The constructor rebuilds everything from the journal without writing to it.
- **`CommandClient`**:
  - It waits for `Welcome` before sending commands.
  - It then finishes lost commands with `kUnknown` and sends the rest in order, with a correct `acked`.
  - Reconnects wait 100 ms, doubling up to 5 s.
- **Tests**:
  - There are directed tests for the client and for the server.
  - A test with 300 random seeds breaks connections, restarts the machine and forgets sessions. It checks that no command runs twice and each callback is called exactly once.
  - The random test takes about 3 s, or 10 s with sanitizers.

## Decisions the ticket doesn't settle
**Server**
- **Newest connection:** this is the one whose `Hello` arrived last, not the one with the highest number. A replaced connection stays ignored, even if it sends another `Hello`.
- **`Hello` for another session on the same connection:** the connection moves to that session, and the first session then has none.
- **Results dropped immediately:** a result is still sent once when its command finishes, even if it is dropped at that moment.
- **Changed `window` after a restart:** results already dropped stay dropped. If the window got smaller, the extra results go when the next command finishes.
- **Saving `acked`:** it is only saved along with run and result records, because known commands must not add any.
- **Unreadable journal record:** the constructor throws `std::runtime_error`, because skipping the record could run a command twice.

**Client**
- **Connection breaks while lost commands are being finished:** the remaining ones still finish right away with `kUnknown`.
- **Repeated calls:** a second `Welcome` on a connection is ignored. So is a second `on_disconnected()` without a `connect()` in between.

## Outside this ticket
- **Journal size:** the journal only ever grows, because its interface has no way to shorten it.
- **Host program restarts:** if the host restarts with the same `SessionId`, its numbering begins at 1 again. The machine would then answer new commands with old results or `Refused`. The host needs a new `SessionId` in that case.