I've implemented all twelve requirements, and all four field reports are fixed. The code builds without warnings. The existing test and three new ones pass, both normally and with the address and undefined-behavior sanitizers. I haven't committed anything or touched files owned by other teams.

## Changes
- **Server:** The journal now records four things: a session starting, a command about to run, a result, and a session being forgotten. The server only sends a `Welcome`, runs a command or sends a result once the matching record is safe. If a command was running when the program stopped, it is answered with `Refused` after the restart and never runs again.
- **Client:** A single loop first finishes the commands the machine has forgotten, then sends the rest in order. Calls that arrive in the middle of this can't reorder or repeat anything. Reconnecting now waits as the ticket describes.
- **Tests:** Client and server each have their own test. A third test runs both together through 500 random runs with broken connections, late messages and restarts. It checks that nothing runs twice and that every callback is called once.

## Decisions the ticket doesn't settle
- **Newest connection:** This is the one whose `Hello` arrived last, because `ports.hpp` only says connection numbers are new, not that they go up. If an old connection's `Hello` could arrive after a newer one's, the old one would take over the session, and the host would wait until its connection breaks. Please check with the platform team that this can't happen.
- **Unusual `Hello`s:** A second `Hello` on a current connection gets another `Welcome`. If it names a different session, the connection moves to that session.
- **Changing `window` between restarts:** Each result record includes the window size, so a larger window later doesn't bring dropped results back or let those commands run again.
- **Session count:** `sessions()` counts a session from its `Hello`, even before its record is safe.
- **Early disconnect:** If the connection breaks while the client is reporting forgotten commands as `kUnknown`, it still reports the rest straight away.
- **Unreadable journal records:** These are skipped silently.

## Known limits
- **Journal size:** The journal only grows, because its interface has no way to shorten it.
- **Host program restarts:** `CommandClient` starts again at command 1. If it uses the same session number while the machine still remembers that session, new commands can get old results or be refused. The host needs a new session number each time it starts.