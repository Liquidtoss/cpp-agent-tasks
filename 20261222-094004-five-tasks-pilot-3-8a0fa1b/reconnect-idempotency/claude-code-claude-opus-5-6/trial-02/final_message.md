I implemented LINK-302 on both sides. The code builds without warnings, and all four test programs pass, both normally and with AddressSanitizer and UBSan. I haven't committed anything, and none of the files owned by other teams were touched.

## What changed

**`CommandServer`**
- **Journal:** it records four things: session remembered, session forgotten, command started and command finished.
- **Safe first:** a command runs only once its "started" record is safe. `Welcome` and `Result` are sent only once their records are safe.
- **After a restart:** the constructor rebuilds the state from the journal and writes nothing. Commands that were running are answered with `Refused`.
- **Window:** each "finished" record stores the window size used at the time. Restarting with a different window therefore can't bring dropped results back or make an old command look new.

**`CommandClient`**
- **Unknown commands:** each command remembers which memory number it was last sent to. After a `Welcome` with a different number, those commands finish with `kUnknown` before anything is sent.
- **Order:** a single loop does all the sending, so calls back from the network or a callback can't reorder or repeat commands.
- **Reconnecting:** the wait follows the ticket, from 100 ms up to 5 s.

**Tests**
- There are separate tests for the client and the server, plus shared fakes in `tests/link_test_util.hpp`.
- A randomized test runs both sides through 300 seeds of connection breaks, late messages, crashes and lost records. It checks that no command runs twice and that every callback is called exactly once. It takes about 3 s, or 14 s with sanitizers.

## Decisions the ticket doesn't settle

- **Newest connection:** this means the one whose `Hello` was handled last, because `ports.hpp` doesn't say connection numbers go up. A replaced connection is ignored until it disconnects, even if it sends another `Hello`.
- **Second `Hello` on the current connection:** the same session gets another `Welcome` (just one if the first is still waiting for the journal). A different session takes over the connection.
- **Smaller window after a restart:** when the next command finishes, the server drops as many results as needed to fit, not just one.
- **Window of 0:** each result is sent once, and a repeat gets `Refused`.
- **Refused commands:** no record is written for them.
- **Forgetting a session:** it takes effect at once, without waiting for its record to be safe. The ticket allows a forgotten session to come back after a restart.
- **Unexpected messages on the host:** results for commands that already finished are ignored, and so is a second `Welcome` on the same connection.
- **Damaged journal:** a truncated record, or one for an unknown session, makes the constructor throw, because skipping it could run a command twice.

**Journal growth:** the `Journal` interface has no way to remove records, so the journal grows forever and restarts get slower. Fixing that needs a change to `ports.hpp` by the platform team.