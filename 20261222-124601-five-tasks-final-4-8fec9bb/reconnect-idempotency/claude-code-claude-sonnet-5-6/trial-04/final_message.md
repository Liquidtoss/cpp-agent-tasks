All four reported problems are fixed. The code builds, the existing test and the new ones pass, including under AddressSanitizer and UndefinedBehaviorSanitizer, and I didn't edit any file owned by another team.

**Changes**
- **Server** (`command_server.cpp`):
  - It now has sessions, and writes to the journal that a command is starting before it runs it (reports 1 and 4).
  - A result is sent only once it's safe in the journal, and goes to the session's current connection (report 2).
  - It also limits how many results it keeps, forgets idle sessions, and rebuilds its state from the journal after a restart. The new constructor arguments have defaults, so existing callers still compile.
- **Client** (`command_client.cpp`): it waits for `Welcome` before sending commands, and reports `kUnknown` if the machine may have forgotten a command it was sent. It reconnects with a wait that doubles from 100 ms to 5 s (report 3).
- **Tests:** `test_server.cpp` and `test_client.cpp` cover the requirements. `test_link_faults.cpp` runs 5000 random seeds with disconnects, restarts and slow journals. As a check, I planted three bugs in a scratch copy, and it caught all of them.

**Decisions the ticket doesn't settle**
- **"Newest connection"** means the highest connection number, so a late `Hello` from an older connection is ignored. This assumes the network layer's numbers only go up. `ports.hpp` only says they are new, so please confirm with the platform team.
- **Changing sessions:** a connection that sends `Hello` for a different session leaves the old one. A connection that has been taken over is ignored completely.
- **Repeated `Hello`:** each one on the current connection gets its own `Welcome`.
- **Early commands:** a command that arrives after `Hello` but before the `Welcome` has gone out is still processed.
- **Forgetting** isn't written to the journal, so a restart can bring a forgotten session back, which the ticket allows.
- **`acked`** is saved in the records written when a command starts and when it finishes. No record is added just to save it.
- **Changing `window` between restarts** applies the new value to old records. A larger one can bring back results that had been dropped.

**Limits to know about**
- **The journal grows forever.** `Journal` has no way to remove records, and every restart reads all of them, including forgotten sessions. The platform team would need to add compaction.
- **Host restarts aren't covered.** `CommandClient` saves nothing and numbers commands from 1. A restarted host that reuses its `SessionId` could get old results for new commands, which then never run. Until that's handled, a restarted host should use a new `SessionId`.
- **Bad journal records:** the record format has no version or checksum. A truncated record makes the constructor throw, but other damage may go unnoticed.