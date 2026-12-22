I've rewritten `CommandClient` and `CommandServer` to cover all 12 requirements in the ticket. The code builds without warnings, and all four tests, including the existing `test_link_basic`, pass both normally and with the sanitizers. I haven't committed anything and didn't touch any file owned by another team.

## Changes
- **`CommandServer`**:
  - It journals each new session, each command before it runs, and each result before it is sent. `Welcome`, running a command and `Result` all wait until their record is safe.
  - The constructor rebuilds everything from the journal. Commands that were running when the program stopped are answered with `Refused`.
- **`CommandClient`**:
  - It remembers which memory number each command was last sent under, so after a `Welcome` with a new number it knows which commands to finish as `kUnknown`.
  - A single send loop keeps commands in order, even when the network or a callback calls back into the client.
  - Reconnecting waits 100 ms, doubling up to 5 s.
- **Tests**:
  - There is one new test file for each side, plus shared fakes in `tests/fakes.hpp`.
  - A simulation runs 400 random scenarios with broken connections, late disconnect notices, crashes that lose unsafe records, and forgotten sessions. It checks that no command runs twice and that every callback is called exactly once.
  - To check the simulation, I broke the code on purpose in four ways. It caught three. The fourth, sending `Welcome` before its record is safe, is checked in the server test, though I didn't run that test against the broken code.

## Decisions the ticket doesn't settle
- **Newest connection:** this is the one whose `Hello` arrived last, because `ports.hpp` doesn't say that connection numbers go up.
- **Repeated `Hello`:** a second `Hello` on the same connection is ignored, as is a second `Welcome` on the host.
- **Forgetting isn't journaled:** a forgotten session comes back after a restart and times out again, which the ticket allows.
- **Results already covered by `acked`:** if a command finishes after the host has acknowledged its number, the result is still sent once but not kept.
- **Commands lost in a restart:** they don't count towards `window`, and are remembered until `acked` passes them.
- **Unreadable journal records:** records of an unknown type are skipped.
- **Empty callbacks:** `submit()` accepts an empty callback and just doesn't call it.

## Limits to know about
- **The journal only grows:** the `Journal` interface can only add records, so shrinking it needs a change from the platform team.
- **Host program restarts:** command numbers start at 1 again, so a restarted host that reuses its `SessionId` could get old results or `Refused` for new commands. It needs a new `SessionId` each time it starts.