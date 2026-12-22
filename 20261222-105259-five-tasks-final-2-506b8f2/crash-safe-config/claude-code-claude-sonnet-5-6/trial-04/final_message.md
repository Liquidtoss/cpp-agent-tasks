`ConfigStore` now migrates to version 3, has `rollback()`, and is built to survive power failures and failing file operations. The build succeeds, and all tests pass both normally and with the sanitizers.

**Changes**
- **Saving:** no config file is written in place any more. Both new files are written to temporary files and synced, a marker file commits the change, and they are then renamed into place. The next call finishes a change that has a marker and discards one without.
- **Field reports:** the atomic writes address the empty file after a power failure. `<name>.bak` and `rollback()` cover going back to the old software. Short writes, failed writes and failed syncs now return `kIoError` instead of `kOk`.
- **Migration:** versions 1 and 2 go straight to version 3, with the limits moved to `<name>.limits`. This also fixes an existing overflow when converting large timeouts to milliseconds.
- **Tests:** `test_config_migration.cpp` covers behavior on a healthy disk. `test_config_faults.cpp` injects a power failure or an error at each operation of migration, save and rollback. It runs on a simulated disk, not real hardware, and doesn't try every combination of partly written files or repeated failures.

**One case to check**
If there is already an older `<name>.bak` and a new migration stops before replacing it, `rollback()` puts that **older** file over the current `<name>`, and the current contents are lost. This follows the ticket's wording. If you'd rather keep `<name>` when it was never migrated, that is a small change to `rollback()`.

**Decisions the ticket doesn't settle**
- **`save()` with nothing loaded:** it returns `kNotFound` and writes nothing if there was no successful `open()`, including after `rollback()`.
- **Invalid `set()` calls:** they are silently ignored if the key is empty, is `version`, starts with `#` or contains `=` or a newline, or if the value contains a newline.
- **Migration that would repeat a key:** for example, a version 1 file with both `speed` and `speed_um_s` returns `kCorrupt` and is left unchanged.
- **Misplaced keys:** in version 3, a `limit.` key in `<name>`, or another key in `.limits`, is kept but ignored by `get()`.
- **Version numbers:** above 1000000 is now `kCorrupt`, as the format doc implies. A `.limits` file with a newer version is also `kCorrupt`, not `kTooNew`.
- **Rollback after an interrupted save:** the save is finished first, then the original is restored.
- **Old software after an interrupted upgrade:** if it edits `<name>` without a `rollback()` first, the next `open()` may finish the upgrade over those edits.
- **Failed reads:** `read()` and `list()` can't report errors, so I check one against the other. This assumes a failed `list()` returns nothing rather than a partial list.
- **Extra syncing:** `open()` syncs the directory even on a healthy version 3 config, so it can return `kIoError` if that sync fails.