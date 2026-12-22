All four field reports are fixed. The code builds without warnings, and all four test programs pass, including under AddressSanitizer and UndefinedBehaviorSanitizer. I didn't touch any files owned by other teams, and nothing is committed.

**What changed**

- **`CommandServer`:**
  - It journals a new session before sending `Welcome`, a command before running it, and a result before sending it.
  - It rebuilds its state from the journal after a restart, and answers `Refused` for a command that was running when it stopped.
  - It also handles superseded connections, `acked` and the result window, session expiry and `sessions()`.
- **`CommandClient`:**
  - It waits for `Welcome` before sending commands, and resends them in order.
  - If the machine's memory number has changed, it finishes already-sent commands as `kUnknown`.
  - It reconnects with a doubling wait, from 100 ms up to 5 s.

**Tests** (`tests/test_server.cpp`, `test_client.cpp`, `test_link_faults.cpp`, shared fakes in `fakes.hpp`)

The fault test runs 500 random schedules with broken connections, slow journal writes, restarts and expired sessions. It checks that nothing runs twice and every callback fires exactly once. As a check on the test itself, I broke the code three ways: forgetting lost commands, running before the journal write is safe, and resending forgotten commands. It caught all three, the last only after I added long outages.

**Decisions the ticket doesn't settle**

1. **"Newest connection" means the highest connection number.** This way a delayed `Hello` from an older connection can't take the session back. `ports.hpp` only promises that each number is new, not that it's higher, so **please confirm this with the platform team**. If numbers aren't increasing, a reconnecting host could be ignored.
2. **One connection, a second session:** a `Hello` for a different session moves the connection to that session.
3. **Commands before `Welcome`:** the server accepts them once the connection has sent `Hello`. Nothing runs until its journal records are safe.
4. **Disconnect during the `kUnknown` callbacks:** any commands not yet finished this way are finished after the next `Welcome`.
5. **Callbacks that throw** aren't handled. One thrown while the client is sending or abandoning commands would stop it from sending any more.

**Limits to know about**

- **The journal grows forever.** The `Journal` interface can only read and append, so startup gets slower over time. Compacting it needs a change from the platform team.
- **A very late connection can rerun commands.** This needs an old connection whose first `Hello` arrives only after the session has expired (60 s without a connection by default). The ticket allows it, since the server no longer remembers the session, but the result would still be a tray moving twice.