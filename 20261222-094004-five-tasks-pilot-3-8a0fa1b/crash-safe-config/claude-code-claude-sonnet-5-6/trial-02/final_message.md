`open()` now migrates version 1 and 2 files to version 3, `rollback()` is added, and `save()` updates both files together. The build succeeds and all tests pass, with and without sanitizers. No file owned by another team was edited.

**The three field reports**
- **Empty file after a power failure:** no configuration file is overwritten in place any more. Each one is written to a temporary file, synced, then renamed over the old one.
- **No way back:** the migration keeps the original in `<name>.bak`, and `rollback()` restores it.
- **Success reported on a full disk:** every write, sync, rename and removal is now checked, and short writes are continued.

**How the two files change together**
- **Migration:** `<name>.bak` and `<name>.limits` are written first. Renaming the new `<name>` into place comes last and commits it.
- **Save:** both new contents go into `<name>.commit.tmp` first. If the save is cut off, the next `open()` finishes it.

I also fixed an overflow when converting large timeouts to milliseconds.

**Tests:** `tests/test_config_v3.cpp` covers normal behaviour. `tests/test_config_faults.cpp` fails each file operation and cuts the power at each one, using a new simulated disk in `tests/crash_fs.hpp`. That disk is my reading of `fs.hpp`, not the real hardware.

**Limits you should know about**
- **Between a cut-off save and the next `open()`,** `<name>.limits` can be new while `<name>` is still old. Each file is complete, but the safety controller or old software could read that mix.
- **A failed read** is told apart from a missing file by checking `list()`, because `read()` returns empty for a missing file. If both fail at once, the file looks missing. The platform team could close this gap by having `Fs` report errors separately.

**Decisions the ticket doesn't settle**
- **Rollback loses later changes:** anything saved after the migration is gone.
- **Name clashes:** a file with both `timeout` and `timeout_ms` (version 1), or an old speed key alongside `speed_um_s`, returns `kCorrupt` and is left unchanged. Converting it would create a duplicate key.
- **Version numbers above 1000000** now return `kCorrupt` instead of `kTooNew`, following `docs/format.md`.
- **`save()` with nothing loaded** (before `open()`, or after `rollback()`) returns `kNotFound` and writes nothing.
- **Unreadable settings:** `save()` returns `kCorrupt` for an empty key or a newline in a setting. A key containing `=` or starting with `#` is still not rejected, and `set("version", …)` can still change the version line.
- **A `limit.` line left in a version 3 `<name>`** is kept but ignored; `get()` reads limits only from `<name>.limits`.
- **A leftover commit record** is applied only if `<name>` is still version 3, so it can't overwrite a file from older or newer software. Comments another program adds between a cut-off save and the next `open()` can be overwritten.
- **Every `save()` rewrites through the commit record,** even if only one file changed. This needs free disk space for about two extra copies of the configuration.

I also added one line to `README.md` about the new test disk. Nothing is committed.