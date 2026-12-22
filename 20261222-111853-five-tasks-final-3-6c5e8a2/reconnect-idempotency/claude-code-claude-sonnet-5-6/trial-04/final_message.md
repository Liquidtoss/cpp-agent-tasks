I've implemented the requirements for both `CommandServer` and `CommandClient`, fixing all four field reports. The code builds and all tests pass, including with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team.

**Changes**
- **Server:** it records each command in the journal before running it, and each result before sending it. On restart it rebuilds its state from those records, and a command that was running is answered with `Refused`. It also handles newest-connection-wins, the result window and forgetting idle sessions.
- **Client:** it waits for `Welcome` before sending commands, resends unfinished ones in order, and gives up with `kUnknown` if the machine's memory number has changed. It reconnects with the 100 ms to 5 s backoff. A repeated `Result` no longer creates an empty entry and calls an empty callback.
- **Tests:** I added targeted tests for each side, plus 500 randomized runs with broken connections, restarts, late disconnects and synchronous callbacks. I also broke the code on purpose in four places, and the tests caught each one.

**Before you ship**
- **The journal grows forever.** `Journal` has no way to remove or compact records, and every result is stored in it. Disk use and startup time will keep rising, so it's worth asking the platform team for compaction.
- **Connection numbers are assumed to increase.** `ports.hpp` only says each connection gets a "new" number. I treat a lower number as an older connection, so a late `Hello` from a dead connection can't take the session back. Please confirm this with the platform team: if numbers can be random, valid reconnects would be ignored.

**Other decisions the ticket doesn't settle**
- **Forgetting isn't journaled.** After a restart, forgotten sessions come back until they time out again, which the ticket allows.
- **Changing `window` across a restart** changes which results are kept. A larger one can bring dropped results back, and relaxes the refusal of old, never-seen numbers.
- **A result dropped as soon as it finishes** (it has the lowest number in a full window) is still sent once.
- **Messages the client doesn't expect**, such as a repeated `Welcome` or a `Result` for an unknown command, are ignored.
- **One connection that sends `Hello` for a second session** leaves the first session and joins the second.
- **The journal format has no version number or corruption checks.** A damaged record would make the server fail to start, or be misread.