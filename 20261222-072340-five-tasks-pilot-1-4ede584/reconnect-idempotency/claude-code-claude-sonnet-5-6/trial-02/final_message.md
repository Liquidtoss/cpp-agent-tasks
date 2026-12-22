All three field reports are fixed and the behavior in points 1–11 is implemented. The code builds, and all four test programs pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. Nothing is committed, and no file owned by another team was edited.

**Check this before shipping: host restarts**

A new `CommandClient` numbers its commands from 1 again. If a restarted host reuses its old `SessionId` while the machine still remembers it, a new command can get an old command's result and be reported `kDone` **without running**. It can also be `Refused`. The old server ran everything, so this risk is new.

Each `CommandClient` instance needs a `SessionId` that has never been used before. `messages.hpp` says it "identifies a host", so please confirm with whoever creates the client that it isn't a fixed per-machine ID.

**Changes**
- **`CommandServer`:** tracks sessions, never reruns a remembered command, keeps and drops results, and forgets idle sessions. It has the new constructor and `sessions()`.
- **`CommandClient`:** waits for `Welcome`, resends in order, reports `kUnknown` when the machine has forgotten the session, sends `acked`, and backs off when reconnecting.
- **Reentrancy:** commands stay in order even if `send()` or a callback calls back into the client.
- **Tests:** `test_command_client.cpp` and `test_command_server.cpp` cover the required behavior. `test_link_random.cpp` runs both sides over 500 random unreliable-network runs; it doesn't cover the server forgetting a session. They share `test_link_support.hpp`.

**Decisions the ticket doesn't settle**
- **Second `Hello` on a connection:** for the same session, the server answers `Welcome` again. For a different session, the connection moves to it and the old session is left without one.
- **Replaced connections:** they stay ignored, even if they send another `Hello`.
- **When sessions are forgotten:** only in `tick()`, so a `Hello` that arrives after the timeout but before the next `tick()` still resumes the session.
- **Duplicate `Welcome`:** the client ignores a second one on the same connection.
- **`kUnknown` outcomes:** `result` is an empty string.
- **Connection breaking during `kUnknown` callbacks:** the remaining forgotten commands still finish right away.
- **Early callbacks:** if an answer arrives during `send()`, a callback can run before `submit()` has returned the command's number.
- **Exceptions:** callbacks are assumed not to throw. One that throws during a send could stop the client from sending anything more.

**One limit of the spec:** the client doesn't cap how many commands are unfinished. If a break loses the results of more than `window` (64) finished commands, the oldest ones end as `kUnknown`. They are not run again.