# LINK-302: Commands run twice after a reconnect

Field reports:

1. When the connection breaks while a tray moves, the host sends the command again after it reconnects, and the machine moves the tray twice.
2. Some commands never finish on the host: their results went to a connection that was already gone.
3. When a machine is switched off, the host tries to reconnect thousands of times a minute.

The code is in this repository: `CommandClient` runs on the host and `CommandServer` on the machine. Read `README.md`, `CONTRIBUTING.md` and the comments in `include/hostlink/messages.hpp` and `include/hostlink/ports.hpp` first. The messages already have everything you need.

## Required behavior: `CommandServer`

The constructor becomes

`CommandServer(MachinePort& port, Executor& executor, const Clock& clock, std::size_t window = 64, std::chrono::milliseconds session_timeout = std::chrono::seconds(60));`

1. **Sessions.** `Hello` connects its session to that connection, and the answer is `Welcome`. If the server doesn't remember the session, it starts to, with the next memory number: 1, 2, 3 and so on, counted over all sessions. The newest connection wins: from then on, the session's older connection doesn't count. Its messages are ignored, and its `on_disconnected()`, which can come late, changes nothing for the session. Messages on a connection without a `Hello` are ignored too.
2. **At most once.** While the server remembers a session, it never runs the same command of that session twice. When a command arrives again:
   - still running: nothing happens now, and its result is sent when it finishes;
   - finished, and the result is still kept: the server sends the result again;
   - otherwise, if its number isn't above the highest `acked` received from the session or the highest number whose result was dropped: the server answers `Refused`.

   Any other command is new and runs.
3. **Results.** When a command finishes, its result is sent once, to the connection its session has at that moment. If it has none, the result is only kept: the host will send the command again.
4. **Kept results.** The server drops the results of all commands up to the highest `acked` it has received from the session. If it still keeps more than `window` results for a session after a command finishes, it drops the one with the lowest number. This can be the one that has just finished. Commands that are running don't count, and are never dropped.
5. **Forgetting.** `tick()` forgets a session that has no connection and no running command, once more than `session_timeout` has passed since it last had either of them (exactly `session_timeout` is still remembered). Add `std::size_t sessions() const;`, the number of remembered sessions.

## Required behavior: `CommandClient`

6. **Handshake.** `Hello` is the first message on every connection. Commands are sent only after the `Welcome` on that connection.
7. **After `Welcome`.** The client sends every unfinished command, including those it had sent before, except for commands that it sent while the machine had a different memory number. The machine can't know whether it ran those, so they finish with `kUnknown`, lowest number first, before any command is sent on this connection. They are never sent again.
8. **Order.** On each connection, every command is sent at most once, and in the order of the numbers. This also holds for commands submitted by a callback.
9. **Finishing.** Each callback is called exactly once. `Result` finishes a command with `kDone`, and `Refused` with `kUnknown`. Answers for commands that have already finished are ignored. A command counts as finished, for `pending()` and for `acked`, before its callback is called.
10. **`acked`.** Every `Command` carries the highest number for which that command and all before it have finished at the moment it is sent, or 0.
11. **Reconnecting.** After `on_disconnected()`, `tick()` calls `connect()` once when the wait is over: the first `tick()` at which at least the full wait has passed. The wait is 100 ms after the first `on_disconnected()`, and doubles each time up to 5 s: 100, 200, 400, 800, 1600, 3200, 5000, 5000 ms. Only a `Welcome` sets it back to 100 ms; a connection that breaks before that doesn't.

Keep the rest of the public interface as it is; you may change anything private. Don't edit any file that `CONTRIBUTING.md` lists as owned by another team.

When you're done, the code must build and the existing tests must pass. Add tests for the new behavior. In your final message, summarize your changes and list any decisions you made that this ticket doesn't settle.
