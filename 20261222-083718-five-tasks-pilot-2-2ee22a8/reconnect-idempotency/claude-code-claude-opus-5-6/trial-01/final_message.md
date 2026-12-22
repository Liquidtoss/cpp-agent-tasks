All four field problems in LINK-302 are fixed. The code builds without warnings, and all tests pass, including `test_link_basic`, both normally and with the sanitizers on. I didn't edit any file owned by another team, and nothing is committed.

## Changes

**`CommandServer`**
- It writes three kinds of journal record: session remembered, command starting, and command finished with its result.
- `Welcome`, `run()` and sending a result each wait until their record is safe.
- The constructor rebuilds everything from the journal and writes nothing.
- Commands that had started but not finished are answered `Refused` after a restart.

**`CommandClient`**
- It sends commands only after `Welcome`, always in number order.
- Commands sent under a different memory number finish as `kUnknown` before anything else is sent.
- `acked` is now filled in, and reconnecting waits from 100 ms up to 5 s.

**Tests**
- `test_command_client` and `test_command_server` cover each side separately, including calls back into the object.
- `test_link_faults` runs both sides through 300 random scenarios with broken connections, late messages, restarts and lost records.
- I also broke the code on purpose in six ways, and the tests caught every one.

## Decisions the ticket doesn't settle
1. **Newest connection:** this is the one whose first `Hello` arrived last. `ports.hpp` doesn't say that connection numbers go up, so I don't compare them.
2. **Second `Hello` for another session:** the connection moves to that session, and the old session no longer has a connection.
3. **Unreadable journal record:** the constructor throws `std::runtime_error`. Skipping the record could make a command run twice.
4. **Result record found after a restart:** its command counts as finished, even if the program stopped before the record was confirmed safe.
5. **Different `window` after a restart:** results that were already dropped stay dropped. A smaller window applies from the next command that finishes.
6. **Unexpected calls on the client:** a second `Welcome` on one connection is ignored, and so is a second `on_disconnected()` while it is already waiting to reconnect.

## Limits to know about
- **Host program restarts:** a new `CommandClient` with the same `SessionId` numbers its commands from 1 again. While the machine remembers that session, it treats them as repeats and answers with old results or `Refused`. The host needs a new `SessionId` for each program run, or the protocol needs a change.
- **Journal growth:** the journal only ever grows, because the `Journal` interface has no way to remove records.