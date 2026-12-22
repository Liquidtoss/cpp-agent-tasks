All three field problems are fixed in `CommandClient` and `CommandServer`, with one serious gap for machine restarts (below). The code builds, and the existing test and the new ones pass, both normally and with AddressSanitizer/UBSan.

**Still unsafe: a machine restart can run a command twice.** The server keeps everything in memory, so after a power cycle it numbers memories from 1 again. A host that sent a command under memory 1 before the restart sees memory 1 again, resends it, and the new server runs it, possibly moving the tray twice. This breaks the promise in `messages.hpp` that a number is never used twice. The ticket's "1, 2, 3" numbering and the constructor give no way to avoid it. Fixing it needs something that survives restarts, such as a stored counter or boot number that seeds the memory numbers. I'd raise this before relying on the fix in the field.

**Changes**
- **Server:** it now tracks sessions, lets the newest connection win, never reruns a command it remembers, keeps a limited number of results, and forgets idle sessions. I added `sessions()` and the two new constructor arguments, which have defaults so existing callers still work.
- **Client:** it waits for `Welcome`, resends in order, reports `kUnknown` when the machine has forgotten the session, fills in `acked`, and backs off from 100 ms to 5 s between reconnects.
- **Tests:** `test_server.cpp`, `test_client.cpp` and `test_link_lossy.cpp` (500 random runs with dropped and late messages), plus a shared `test_support.hpp`. The random runs don't restart the machine or deliver a lost connection's `Hello` late.

I didn't edit any files owned by other teams.

**Decisions the ticket doesn't settle**
- **"Newest" connection** means the one whose `Hello` arrived last. If an old connection's first `Hello` arrived *after* the new one's, the old one would take over and the host's commands would be ignored until it reconnected. Comparing connection numbers would prevent this, but `ports.hpp` only says they're new, not increasing. If the platform team confirms they increase, it's a small change.
- **A second `Hello` for a different session** on the same connection moves the connection to that session, and the old session counts as disconnected.
- **A repeated `Welcome`** on one connection is ignored.
- **If the connection drops while `kUnknown` callbacks are running**, the rest of those commands still finish straight away, since they can never be resent.

**Also check:** each `CommandClient` numbers commands from 1. If a restarted host process reuses its old `SessionId`, the machine may refuse new commands or answer them with old results. The host should pick a new session ID each time it starts.