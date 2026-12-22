CFG-57 is implemented: the store now writes version 3, keeps a backup and has `rollback()`. The code builds, and the existing test and two new ones pass, including with AddressSanitizer and UndefinedBehaviorSanitizer.

**Changes** (`src/config_store.cpp`, `config_store.hpp`)
- **Safe writes:** every write goes to a `.tmp` file, handles short writes, syncs, renames over the target and syncs the directory. Any failure returns `kIoError`. This addresses the full-disk and power-failure reports.
- **Migration:** versions 1 and 2 go to version 3. `<name>.bak` is safely on disk before `<name>` is replaced.
- **Rollback:** `rollback()` copies the backup into `<name>`, then removes the backup.
- **Older bugs fixed:** converting a large `timeout` to milliseconds overflowed, and versions above 1000000 were reported as `kTooNew` instead of `kCorrupt`.

**Tests**
- `test_config_upgrade.cpp` covers the file contents and the refusal cases.
- `test_config_power.cpp`, with the simulated disk in `crash_fs.hpp`, cuts power or injects an error at each file operation, including during recovery. I broke the code six ways on purpose, such as removing a sync, and it caught all six.

**Decisions the ticket doesn't settle**
1. **Key clashes:** a version 1 or 2 file that already uses a new key name (say `speed` and `speed_um_s`) returns `kCorrupt` and is left alone. Migrating it would create a duplicate key or drop a line.
2. **Refused saves:** `save()` returns `kCorrupt` and writes nothing if the result wouldn't be a valid version 3 file. This covers calling it with no successful `open()`, which would have written an empty file, or a value containing a newline.
3. **Settings in memory:** a failed `open()`, or a `rollback()` that found a backup, clears them, so stale settings can't be saved over the file.
4. **Rollback method:** it copies rather than renaming the backup over `<name>`, so a retry after an error still works. The catch is that it needs free disk space.
5. **Rollback retry:** if only the last directory sync fails, you get `kIoError`, and a retry returns `kNotFound`. The original is already safely in `<name>`, though the backup could reappear after a power failure.
6. **Rollback and later saves:** changes saved after the upgrade are lost on rollback, because it restores the original exactly. The next `open()` by the new software migrates the file again.

**Limits of the file interface**
- `read()` and `list()` can't report errors directly. I treat a failed read of a listed file as `kIoError`, but if both fail you get `kNotFound`, and a partly complete list can't be detected.
- The guarantees assume the file was already on disk before the call. If the old software saved it without syncing, as the current `save()` does, a power failure can still damage it, and this code can't prevent that.

Nothing is committed, and I didn't edit any files owned by other teams.