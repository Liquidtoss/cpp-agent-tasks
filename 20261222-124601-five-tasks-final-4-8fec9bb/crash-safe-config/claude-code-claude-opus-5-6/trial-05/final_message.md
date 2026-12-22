CFG-57 is done: `ConfigStore` now migrates to version 3, keeps a backup and can roll back. A power failure or disk error at any point leaves a usable configuration. The code builds without warnings, and all tests pass, both normally and with the sanitizers. Nothing is committed yet.

## Changes
- **Saving:** both files are written in full to temporary files, then recorded together in `<name>.journal.tmp`. Only then do they replace the real files. If the power fails after that point, the next `open()` finishes the save. If the disk is full, `save()` returns `kIoError` and the old configuration stays.
- **Migration:** `<name>.bak` and `<name>.limits` are safely on the disk before `<name>` itself is replaced.
- **Rollback:** the original goes back first, and the other files are removed afterwards. It needs no disk space for new files, so it's designed to work on a full disk too.
- **Existing bugs fixed:**
  - Large timeouts overflowed during migration.
  - Bad values in version 2 files weren't detected.
  - Versions above 1000000 were reported as too new instead of corrupt.
- **Tests:**
  - `test_config_v3.cpp` covers normal behaviour.
  - `test_config_faults.cpp` injects a failure at each disk operation, cuts the power at each one, and checks the possible disk states. It takes about 9 seconds, or 31 with sanitizers.
  - To check the tests themselves, I removed ten safety steps one at a time. Nine were caught; the tenth is a redundant sync.
- **README:** it now describes the files on the machine and the new test helper.

## Decisions the ticket doesn't settle
1. **`save()` without a successful `open()`** returns `kIoError` and changes nothing. This also applies after a rollback or a failed `open()`; otherwise it could overwrite a good file.
2. **`save()` returns `kCorrupt`** and changes nothing if `set()` was given something the format can't hold, such as a newline.
3. **Name clashes:** if an old file already contains the new name of a setting (for example `timeout` and `timeout_ms` in version 1), `open()` returns `kCorrupt`. Migrating would create a duplicate key, and possibly the wrong timeout.
4. **Version 2 names in a version 1 file** are treated as unknown settings and left unchanged, and the same goes for version 1 names in a version 2 file.
5. **Late errors:** a call can return `kIoError` even though its result takes effect at the next `open()`, for example if only the final cleanup failed.
6. **`rollback()` doesn't check `<name>.bak`:** it restores whatever is there. If a migration stops before replacing an older backup, rolling back restores that older backup.