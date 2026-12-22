All four field reports are fixed: `CommandClient` and `CommandServer` now do what your 12 requirements describe. The build has no warnings, and all tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team.

**Changes**
- **Server:** it journals sessions, command starts, results and acknowledgements. It sends `Welcome`, runs a command and sends a `Result` only once the matching record is safe. A command that was running at a restart is answered `Refused`. It also handles `window`, forgetting, `sessions()`, and newest-connection-wins.
- **Client:** it waits for `Welcome`, finishes possibly-forgotten commands as `kUnknown`, keeps send order even when calls come back into it, sends `acked`, and backs off from 100 ms to 5 s.
- **Tests:** I added `test_server`, `test_client` and `test_faults`, with shared fakes in `tests/fakes.hpp`. `test_faults` does 1,500 random runs with dropped connections, late messages, a slow journal and machine restarts. It caught all five bugs I planted to check it.

**Please check this assumption**
"Newest connection" means **the highest `ConnectionId`**. `ports.hpp` only promises that each number is new, not that numbers increase. I did this because an old connection's first `Hello` can arrive after a newer one's. If the latest `Hello` won, the stale connection would take over and the host could wait forever. Please confirm with the platform team that numbers go up while the program runs.

**Other decisions the ticket doesn't settle**
- A repeated `Hello` on the current connection gets another `Welcome`. A `Hello` for a different session on the same connection is ignored.
- A command accepted before a newer connection took over still runs. A `Refused` still waiting for the journal is discarded, and the host's resend gets a new answer.
- Refusing an unknown command can require a new journal record first, so that the refusal still holds after a restart.
- Forgetting a session writes a record but doesn't wait for it.
- Commands lost in a restart don't count toward `window`.
- The client ignores a `Result` or `Refused` for a command it has already decided is `kUnknown`.
- If a callback breaks the connection while such commands are being finished, the rest are still finished right away.

**Limits**
- **Changing `window` between restarts:** with a larger value, some dropped results come back. A number that was refused only because of a dropped result, and was never received, could then run. The provided client sends in order, so I don't expect this in practice.
- **Journal size:** it grows without limit, because `Journal` has no way to remove or compact records. You may want to raise that with the platform team.