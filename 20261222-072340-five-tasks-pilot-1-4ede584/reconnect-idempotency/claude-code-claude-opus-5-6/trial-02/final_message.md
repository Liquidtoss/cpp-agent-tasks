LINK-302 is implemented. After a reconnect, the machine never runs a command twice while it remembers the session, and results go to the host's current connection. The host's retries now wait from 100 ms up to 5 s. The build has no warnings, and all four test programs pass, both normally and with the address and undefined-behaviour sanitizers.

## Changes
- **`CommandServer`**:
  - It keeps a record per session: memory number, current connection, running commands and kept results.
  - It ignores replaced connections.
  - It has the new constructor and `sessions()`.
- **`CommandClient`**:
  - It sends commands only after `Welcome`, in number order and with the right `acked`.
  - Commands sent under a different memory number finish with `kUnknown` before anything is sent.
  - One loop does all the sending, so callbacks, breaks or reconnects in the middle of a send can't reorder or repeat commands.
- **Tests**:
  - There is one new test file for each class.
  - `test_link_faults.cpp` runs both sides over a randomly breaking network with 200 fixed seeds. It checks that no command runs twice and every callback is called exactly once.
  - The fakes they share are in `tests/test_support.hpp`.

I didn't edit any files owned by other teams.

## One risk to settle
**Restarting the machine's software can still cause a wrong or double run.** The ticket numbers memories 1, 2, 3…, and the count starts again at 1 with each new `CommandServer`. `messages.hpp` says a number is never used twice. If the host saw memory 1 before the restart and sees 1 again after it, it resends its unfinished commands, and the machine may run them a second time. Fixing this needs a counter that survives restarts, or a different numbering rule.

## Decisions the ticket doesn't settle
- **Newest connection:** this is the one whose `Hello` the server handled last, because `ports.hpp` doesn't say connection numbers go up. A further `Hello` on a replaced connection is ignored.
- **Second `Hello` on a current connection:** for the same session, it gets the same `Welcome` again. For another session, the connection moves over and the first session loses it.
- **Command finishing at or below `acked`:** its result is sent but not kept.
- **Break while `kUnknown` callbacks are running:** the remaining lost commands still finish immediately, without waiting for the next `Welcome`.
- **Unknown command numbers:** the client ignores answers for numbers it never submitted.
- **Empty callbacks:** `submit()` now accepts one, where it used to throw when the result arrived.