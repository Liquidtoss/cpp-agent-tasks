All four field problems are fixed in `CommandClient` and `CommandServer`. The code builds, and the existing test and the new tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't touch any file owned by another team, and nothing is committed.

**Changes**
- **Running twice:** the server journals a command before running it and journals the result before reporting it. It refuses anything it can't vouch for. The client doesn't resend commands the machine may have run and forgotten.
- **Lost results:** a result goes to the session's current connection, and a resent command gets the kept result.
- **Reconnect storm:** the wait starts at 100 ms and doubles to 5 s.
- **Restarts:** the server rebuilds its state from the journal.
- **Tests:** `tests/test_server.cpp` and `tests/test_client.cpp` cover specific cases. `tests/test_chaos.cpp` runs 500 random sessions with broken connections, late disconnects, slow journal writes and restarts.

**Decisions the ticket doesn't settle**
1. **"Newest connection" means the latest `Hello`,** not the highest `ConnectionId`, because `ports.hpp` doesn't promise the numbers increase. So if an old connection's first `Hello` arrived after the new one's, the old connection would take over the session. If the numbers always increase, ask the platform team to say so, and comparing them would close this.
2. **One extra journal record:** if the server can refuse an unknown command only because of an `acked` it hasn't saved yet, it saves it first and then sends `Refused`. Without this, a restart could make that command look new.
3. **A known command whose `acked` covers itself** (a correct client never sends this) gets its answer first, and then the result is dropped.
4. **Repeated or odd `Hello`s:** each one gets a `Welcome`. A replaced connection is ignored entirely, even if it names another session. A live connection that switches session leaves the old one.
5. **Forgetting isn't journaled,** so a restart brings forgotten sessions back until they time out again. The ticket allows this.
6. **Client:** a second `Welcome` on the same connection is ignored, and a `kUnknown` outcome has an empty result.

**Before you deploy**
- **The journal grows without limit.** `Journal` can only read and append, so old records can't be removed, and startup gets slower over time. Fixing this needs a change to `ports.hpp` from the platform team.
- **Journal assumptions:** I assumed that any record `read()` returns after a restart is there for good. Records have no version or checksum, so a damaged one can make the constructor throw or be misread.