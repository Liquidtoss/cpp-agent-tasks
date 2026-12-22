I've implemented LINK-302 in `CommandClient` and `CommandServer`, and all three field problems are fixed. The code builds without warnings, and the existing test and three new ones pass, both normally and with `LINK_SANITIZE=ON`. I haven't committed anything, and I didn't edit any files owned by other teams.

## Changes

**`CommandServer`**
- It remembers each session's connection, running commands and kept results, so a command that arrives again never runs again while the session is remembered.
- Results go to the connection the session has when the command finishes.
- A connection that has been replaced is ignored completely, including a late `on_disconnected()`.
- `tick()` forgets idle sessions, and `sessions()` is new.

**`CommandClient`**
- Each command records the machine's memory number from when it was last sent. After a `Welcome`, commands sent under a different number finish with `kUnknown`, then the rest are sent in order.
- One non-reentrant function does all the sending. Callbacks that submit commands, or connections that break inside `send()`, can't change the order or send a command twice.
- Reconnecting uses the waits from the ticket.

**Tests**
- `test_link_client.cpp` and `test_link_server.cpp` check the individual rules, including calls back during `send()`.
- `test_link_random.cpp` runs both sides over a randomly breaking network with 100 fixed seeds. It checks that no command runs twice and that every callback is called exactly once.

## Decisions the ticket doesn't settle

**Server**
- **Newest connection:** this means the one whose `Hello` arrived last, because `ports.hpp` doesn't say that connection numbers increase. A replaced connection can't take the session back with another `Hello`.
- **Second `Hello` on a connection:** for the same session, it gets the same `Welcome` again. For a different session, the connection moves to that session and the first one counts as disconnected.
- **Result acked while its command was still running:** it is sent once but not kept.
- **Forgetting only happens in `tick()`:** a `Hello` that arrives after the timeout but before the next `tick()` still finds the session.

**Client**
- **Second `Welcome` on a connection:** it is ignored.
- **Connection breaks while commands are finishing with `kUnknown`:** the remaining ones still finish right away, since that memory number never comes back.
- **Commands submitted by a callback that runs inside `send()`:** they are sent as soon as that `send()` returns.
- **Repeated `on_disconnected()` while already waiting:** it neither restarts nor lengthens the wait.

## Remaining risk

If the host program restarts with the same `SessionId`, its command numbers start at 1 again. While the machine still remembers the old session, it would treat the new commands as repeats and answer with old results or `Refused`. The host needs a new `SessionId` each time the program starts, so check that your host code does this.