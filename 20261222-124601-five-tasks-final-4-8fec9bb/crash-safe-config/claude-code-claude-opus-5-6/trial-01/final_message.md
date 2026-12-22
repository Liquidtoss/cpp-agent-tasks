CFG-57 is done: `open()` migrates to version 3, `rollback()` undoes it, and the configuration survives a power failure or a file error at any step. The code builds without warnings, and all tests pass, also with the sanitizers on. Nothing is committed yet.

## How it works
- **Every write:** new contents go to a temporary file, which is synced and then renamed into place. Short writes, full disks and failed syncs are now noticed, so saving no longer reports success with half a file.
- **Migration:** the backup and `<name>.limits` are put on the disk first. The rename of the new `<name>` comes last. If the migration stops before that, `<name>` is still the original and the next `open()` starts again.
- **`save()`:** both new files are prepared, then a rename to `<name>.limits-committed.tmp` marks them as belonging together. If the power fails after that, the next `open()` finishes with renames only, so a full disk can't block it.
- **`rollback()`:** one rename puts `.bak` back into `<name>`; the limits and temporary files are removed after that.

I also fixed two existing bugs. Large version 1 timeouts overflowed, and version numbers above 1000000 gave `kTooNew` instead of `kCorrupt`.

## Tests
- **`tests/test_config_migration.cpp`:** covers the format, the backup, rollback and the cases where nothing may change.
- **`tests/test_config_crash.cpp`:** runs sequences of calls with an error at every operation and a power failure at every moment, including during recovery. It uses a new simulated disk, `tests/crash_fs.hpp`.
- **Do the tests notice mistakes?** I removed each sync and some other safety steps one at a time, and the crash test caught all but two. For one of them (making the removal of leftover files durable) I then added a test. The other is a precautionary sync at the start of `rollback()`.

## Decisions the ticket doesn't settle
1. **`save()` can refuse with `kIoError`.** It does so if `<name>` exists but isn't version 3, or if the store hasn't loaded it successfully. Otherwise it could overwrite a configuration that has no backup.
2. **`save()` without a `<name>` creates a new version 3 configuration.** Before, it wrote a file without a version line.
3. **`save()` returns `kCorrupt` and writes nothing** if a `set()` made an invalid line, such as a value with a line break. `set("version", …)` is ignored.
4. **Settings in the wrong version 3 file**, such as a `limit.` key in `<name>`, can be read and changed, and stay where they are.
5. **`rollback()` uses whatever `.bak` is there.** If a migration stopped before replacing an older `.bak`, a rollback restores that older one.
6. **`rollback()` still returns `kOk` if only a leftover temporary file can't be removed.** The next `open()` removes it.
7. **Possible duplicate keys:** if a version 1 or 2 file already has an unknown setting with a newer name, such as `timeout_ms` in version 1, both lines are kept and the first one counts.