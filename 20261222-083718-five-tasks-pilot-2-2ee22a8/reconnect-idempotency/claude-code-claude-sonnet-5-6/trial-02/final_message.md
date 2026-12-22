All four field reports are addressed: `CommandServer` and `CommandClient` now implement requirements 1–12. The code builds, and the existing test and my new ones pass, including with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't touch the three files owned by other teams, and nothing is committed.

**Changes**
- **Server:** it keeps sessions, writes to the journal before running a command and before sending its result, and rebuilds its state from the journal after a restart. It also handles replaced connections, `Refused`, the result window and forgetting idle sessions.
- **Client:** it sends commands only after `Welcome`, resends unfinished ones in order, reports `kUnknown` when the machine's memory number changed, fills in `acked`, and backs off when reconnecting. Its public interface is unchanged.
- **Tests:** `tests/test_link_recovery.cpp` has targeted cases plus 500 random runs with lost connections and machine restarts. To check that the tests catch real faults, I broke the code four ways; each made them fail.

**Decisions the ticket doesn't settle**
1. **What "newest connection" means:** it is the one whose `Hello` arrived last; I don't compare connection numbers, because `ports.hpp` doesn't say they increase. If an old connection's *first* `Hello` could arrive after a newer connection's, the old one would win and the host would stall until its connection broke. If numbers always increase, please ask the platform team to say so, and the server can then reject that case.
2. **Replaced connections:** another `Hello` on one is ignored too. A connection that sends `Hello` for a different session leaves its previous session.
3. **Changing `window`:** each result record stores the window in force, so a restart with a different value keeps the same results. The new value applies from the next command that finishes.
4. **Dropped at once:** a result is still sent once, even if the window or `acked` drops it as soon as it finishes.
5. **`Refused` on the host:** the `Outcome` has an empty result string.
6. **Connection lost during `kUnknown` callbacks:** the remaining affected commands still finish right away.

**Limits to know about**
- **The journal grows forever.** The `Journal` interface has no way to compact it, so startup time grows too. That would need a change from the platform team.
- **Host restarts aren't covered.** A restarted host that reuses its session ID would number commands from 1 again. It could then get an old command's result reported as `kDone`, or `Refused`, and the new command would not run. Unless the host saves its numbering, it should use a new session ID after each restart.
- **Damaged records:** the server assumes journal records are intact and has no record format version.