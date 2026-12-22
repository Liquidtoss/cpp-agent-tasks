CFG-57 is done: `ConfigStore` now migrates to version 3, saves both files as one change, and can roll back. The code builds without warnings, and all tests pass, both normally and with the sanitizers on. I haven't committed anything, and no file owned by another team was changed.

## How it works
- **Writing:** a file is never written in place. New contents go to a temporary file that is synced and then renamed, and every error is checked, including partial writes.
- **Migration:** it writes `<name>.bak`, then `<name>.limits`, then `<name>`. The old configuration counts until that last rename.
- **`save()`:** both new files are fully on the disk before a single rename makes the change count. If the power fails after that, the next `open()` finishes the save using only renames, so this also works on a full disk.
- **`rollback()`:** it renames `<name>.bak` over `<name>`, so it needs no disk space either. It then removes `<name>.limits` and the temporary files.
- **Two old bugs fixed:** large timeouts no longer overflow, and version numbers above 1000000 are now corrupt instead of "too new".

## Tests
- **`test_config_v3.cpp`** covers the format, routing settings to the right file, and `rollback()`.
- **`test_config_faults.cpp`** fails each operation and cuts the power before each one. It then checks every disk state its simulated disk allows, including a second power cut during recovery.
- **Check on the tests:** I broke the code in ten ways and the fault tests caught eight. The other two only removed extra safety checks.

I also updated the README.

## Decisions the ticket doesn't settle
1. **Name clash:** if an old file already has a setting under a new name (say `timeout` and `timeout_ms` in version 1), `open()` returns `kCorrupt` and changes nothing. Otherwise the key would appear twice.
2. **Invalid saves:** `save()` returns `kCorrupt` and writes nothing if the store holds no valid configuration. Examples are before `open()`, after `rollback()`, or when a value contains a newline.
3. **New machine:** after `open()` returns `kNotFound`, you can set values and `save()` a new version 3 configuration.
4. **Failed migration:** the migrated settings stay readable in memory, and a later `save()` completes the migration, including the backup.
5. **Settings in the wrong file:** a `limit.` setting inside a version 3 `<name>`, or any other setting inside `<name>.limits`, is kept but `get()` doesn't return it.
6. **Unreadable files:** a file that is listed but can't be read gives `kIoError`, not `kNotFound` or `kCorrupt`.
7. **Old backups:** `rollback()` restores whatever is in `<name>.bak`. If a migration fails before replacing an older backup, that older one is restored over the current file.