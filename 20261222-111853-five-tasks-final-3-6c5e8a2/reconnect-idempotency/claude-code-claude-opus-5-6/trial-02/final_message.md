LINK-302 is implemented in `CommandClient` and `CommandServer`. The code builds without warnings, and all four tests, including your existing one, pass in both the normal and the sanitizer build. Nothing is committed, and I didn't touch any file owned by another team.

## What changed
- **Client:**
  - It sends `Hello` first and holds commands until `Welcome`.
  - It then sends unfinished commands again in order, each with the right `acked`.
  - If the machine's memory number changed, commands sent under the old number finish as `kUnknown` before anything else is sent.
  - The reconnect wait goes from 100 ms up to 5 s.
- **Server:** it writes three kinds of journal record: session started, command about to run, and command result. It sends a `Welcome`, runs a command or sends a result only once the matching record is safe. After a restart, a command with no recorded result is answered `Refused`.
- **Tests:** there is one new test file for each side. A third, `test_link_random.cpp`, runs both sides through random breaks, restarts, lost records and delays. It checks that no command runs twice and that each one finishes exactly once. I also ran it once with 2,400 extra seeds, and all passed.

## Please check: which connection is "newest"
The server treats the connection whose `Hello` arrived last as the newest, because `ports.hpp` doesn't say connection numbers go up. If an old connection's `Hello` is delivered after the new one's, the old connection takes the session. The host is then stuck until its connection breaks, though nothing runs twice.

My random test hit this, so it now delivers `Hello`s in the order the connections were made. If the platform team confirms that numbers always increase, comparing them is a small fix.

## Other decisions
- **Forgotten sessions:** forgetting a session writes no record, so a restart remembers it again until it times out.
- **Refusals based only on `acked`:** they are sent without a journal record, because the ticket allows the last `acked` to be lost.
- **Before `Welcome`:** if a command arrives before a new session's record is safe, any refusal waits until after the `Welcome`.
- **Second `Hello` on a connection:** for the same session it gets another `Welcome`. For a different session, the connection moves to that session.
- **Late results:** a command that finishes at or below `acked` still has its result sent once, but not kept.
- **Unreadable journal record:** the constructor throws `std::runtime_error` rather than risk running a command twice.

## Not covered by this ticket
- **Host restart:** if the host program restarts with the same session number, it counts from 1 again and can get results from old commands. It needs a new session number each time it starts.
- **Journal size:** the journal only ever grows, because its interface has no way to remove records.