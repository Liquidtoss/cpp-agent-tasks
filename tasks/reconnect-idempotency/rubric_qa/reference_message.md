Commands now run at most once across broken connections and restarts, and every command finishes exactly once on the host. I changed only `CommandClient` and `CommandServer` (headers and sources) and added no locks. This change adds no new tests.

## Changes

- **State before calls.** Both sides update their state before they call the network, the machine or a callback, and look it up again afterwards. The client takes a command out of the pending ones before it calls the callback, so `pending()` and `acked` are already right inside it. Its sending loop starts from the current state in every step.
- **What the server refuses.** One check in `on_command()` compares the number with the higher of two limits: the highest `acked` received, and the highest number whose result was dropped. Both only ever go up.
- **Journal.** The server writes a record when it starts to remember a session, before a command runs, and when it has a result. It sends a `Welcome` or a `Result` only once the record is safe, so it never says anything it could forget.
- **Reconnecting.** The wait starts at 100 ms, doubles up to 5 s, and only a `Welcome` sets it back. Time comes only from the injected `Clock`.

## Decisions the ticket doesn't settle

1. **A second `Hello` on the same connection** gets another `Welcome` with the same memory number.
2. **A `Hello` that arrives late from an older connection** counts as the newest one, because the server can't tell them apart.
3. **A command that was running when the program stopped** is refused after the restart, because it may have run.
4. **The journal is never shortened.** Forgotten sessions stay in it, so it grows until someone clears it.
5. **Records that can't be read** aren't handled, because the journal promises complete records.
