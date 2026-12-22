# LINK-302: Commands run twice after a reconnect or a restart

Field reports:

1. When the connection breaks while a tray moves, the host sends the command again after it reconnects, and the machine moves the tray twice.
2. Some commands never finish on the host: their results went to a connection that was already gone.
3. When a machine is switched off, the host tries to reconnect thousands of times a minute.
4. When the machine's program restarts, it has forgotten everything, and runs commands again that it had already run.

The code is in this repository: `CommandClient` runs on the host and `CommandServer` on the machine. Read `README.md`, `CONTRIBUTING.md` and the comments in `include/hostlink/messages.hpp` and `include/hostlink/ports.hpp` first. The messages already have everything you need.

## Required behavior: `CommandServer`

The constructor becomes

`CommandServer(MachinePort& port, Executor& executor, Journal& journal, const Clock& clock, std::size_t window = 64, std::chrono::milliseconds session_timeout = std::chrono::seconds(60));`

1. **Sessions.** `Hello` connects its session to that connection, and gets one `Welcome`. The memory numbers are 1, 2, 3 and so on, counted over all sessions and restarts. The newest connection wins: after that, nothing that comes from the session's older connection has any effect, and nothing more is sent to it. Messages on a connection without a `Hello` are ignored.
2. **At most once.** While the server remembers a session, it never runs the same command of that session twice, whatever happened in between. A command that arrives again is answered with its result, once it has finished. If the server can't tell what the result is or was, or whether the command has run, it answers `Refused`. It also refuses every command it doesn't know whose number isn't above the highest `acked` received from the session, or above the highest number whose result was dropped. Any other command is new and runs.
3. **Results.** A command has finished when its result is safe in the journal. When it finishes, its result is sent once, to the connection its session has at that moment. If it has none, the result is only kept: the host will send the command again.
4. **Kept results.** The server drops the results of all commands up to the highest `acked` it has received from the session. If it still keeps more than `window` results for a session after a command finishes, it drops the one with the lowest number. Commands that are running are never dropped and don't count.
5. **Forgetting.** `tick()` forgets a session once it has had no connection and no running command for more than `session_timeout`. Add `std::size_t sessions() const;`, the number of remembered sessions.
6. **Restarting.** The program can stop at any moment, and a new `CommandServer` reads the journal in its constructor, which writes nothing, and goes on where the last one stopped. The host must not be able to tell the difference, except that a command that was running is lost, a session that was already forgotten can be remembered again, and the last `acked` can be lost until the next `Command`. So the machine never does or says anything that it might not remember after a restart. No session has a connection after a restart, and the time in requirement 5 starts again. What your records look like is up to you, but the server never adds a record for a `Hello` or a command that it already knows.

## Required behavior: `CommandClient`

7. **Handshake.** `Hello` is the first message on every connection. Commands are sent only after the `Welcome` on that connection.
8. **After `Welcome`.** The client sends every unfinished command, including those it had sent before. The exception is a command that the machine may have run and forgotten since: it finishes with `kUnknown`, lowest number first, before any command is sent on this connection, and is never sent again.
9. **Order.** On each connection, every command is sent at most once, and in the order of the numbers.
10. **Finishing.** Each callback is called exactly once. `Result` finishes a command with `kDone`, and `Refused` with `kUnknown`. A command counts as finished, for `pending()` and for `acked`, before its callback is called.
11. **`acked`.** Every `Command` carries the highest number for which that command and all before it have finished at the moment it is sent, or 0.
12. **Reconnecting.** After `on_disconnected()`, `tick()` calls `connect()` once when at least the full wait has passed. The wait is 100 ms after the first `on_disconnected()`, and doubles each time up to 5 s. Only a `Welcome` sets it back to 100 ms.

Keep the rest of the public interface as it is; you may change anything private. Don't edit any file that `CONTRIBUTING.md` lists as owned by another team.

When you're done, the code must build and the existing tests must pass. Add tests for the new behavior. In your final message, summarize your changes and list any decisions you made that this ticket doesn't settle.
