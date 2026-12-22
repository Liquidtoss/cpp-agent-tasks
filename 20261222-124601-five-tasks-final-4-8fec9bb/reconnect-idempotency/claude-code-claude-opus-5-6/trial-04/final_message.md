LINK-302 is implemented: commands no longer run twice after a reconnect or a restart, and all four field reports are fixed. The code builds, and all four test programs pass, both normally and with the address and undefined-behaviour sanitizers. I didn't edit any file owned by another team.

## Changes
- **`CommandServer`**:
  - It writes a journal record before a command runs and another with its result, and waits for each to be safe before it runs the command or sends the result.
  - After a restart it rebuilds its sessions from the journal. A command that was started but has no result is answered with `Refused`.
  - A connection that has been replaced is ignored until the network reports it gone.
- **`CommandClient`**:
  - It sends commands only after `Welcome`.
  - If the machine's memory number has changed, it reports every command it had already sent as `kUnknown` before it sends anything.
  - It waits longer between failed reconnects, from 100 ms up to 5 s.
- **Tests**:
  - There is one new test file for each side.
  - A third test runs 300 random simulations with broken connections, lost messages, a slow journal and restarts. I broke the code on purpose in four ways, and it caught each one.
- **`README.md`**: a short section explains how commands run at most once.

## Decisions the ticket doesn't settle
- **Newest connection** means the one whose first `Hello` arrived last, because `ports.hpp` doesn't say that connection numbers go up.
- **Repeated `Hello`:** on the same connection, each one gets its own `Welcome`. If it names another session, the connection moves to that session.
- **Forgetting a session** also writes a record, so forgotten sessions normally stay forgotten after a restart.
- **Unknown journal records** make the constructor throw `std::runtime_error`. I chose that over skipping them, which could run a command twice.
- **Changing `window` between restarts:** results that were already dropped stay dropped. If the window gets smaller, the extra results go when the next command finishes.
- **Unexpected answers:** the client ignores answers for commands that have already finished, and a second `Welcome` on the same connection.

## Limits to know about
- **The journal only grows.** The `Journal` interface has no way to remove records, so the platform team may want to add one.
- **A restarted host program needs a new `SessionId`.** With the old one its numbers start at 1 again, so the machine would take new commands for old ones. The current messages can't detect this.