LINK-302 is implemented: a command no longer runs twice after a reconnect or a restart. The code builds without warnings, and the existing test and the new ones pass, with and without sanitizers. I broke the code on purpose in five places, and the new tests caught each one. Nothing is committed, and I didn't touch any files owned by other teams.

## What changed

**`CommandServer`**
- **Journal order:** every step is safely in the journal before the machine acts on it: the memory number before `Welcome`, the command before it runs, and the result before it is sent.
- **Restart:** the constructor rebuilds its state from the journal. A command that was running when the program stopped is answered with `Refused`.
- **Connections:** results go to the connection the session has when the command finishes. Anything from a replaced connection is ignored, even another `Hello`.
- **Sessions and results:** kept results, `acked`, forgetting and `sessions()` follow the ticket. The record format is described at the top of `src/command_server.cpp`.

**`CommandClient`**
- **Sending:** it remembers which memory number each command was last sent under. After `Welcome` it either sends the command again or finishes it with `kUnknown`.
- **Order:** all sending goes through one loop, so calls back from the network or a callback can't change the order.
- **Reconnecting:** the wait grows from 100 ms to 5 s.

**Tests:** there are separate client and server tests. A third test runs both sides through 500 random sequences of breaks, delays, lost messages and restarts.

## Decisions the ticket doesn't settle

- **Changed `window`:** each result record stores the `window` in force at the time, so a restart with a larger one doesn't bring back dropped results. A smaller one applies when the next command finishes.
- **Forgetting isn't journaled:** every session in the journal is remembered again after a restart, until it times out.
- **Lost `acked`:** if `acked` arrives with a known or refused command, it is only kept in memory. The ticket allows losing it in a restart.
- **`Hello` for another session on the same connection:** the connection moves to the new session, and the old session then has none. Repeating the same `Hello` gets another `Welcome`.
- **Unexpected messages at the client:** it ignores a second `Welcome` on one connection, and answers for commands that are finished or were never sent. A second `on_disconnected()` during a wait doesn't lengthen it.
- **Break during `kUnknown` callbacks:** the remaining forgotten commands still finish right away.

## Outside this ticket

- **Host program restarts:** if it restarts with the same `SessionId`, its numbers start at 1 again. The machine then treats new commands as old ones, and answers with old results or `Refused`. The host needs a new `SessionId` or saved numbering for that.
- **Journal size:** the journal only grows, because `Journal` has no way to remove records. The platform team would have to add one.