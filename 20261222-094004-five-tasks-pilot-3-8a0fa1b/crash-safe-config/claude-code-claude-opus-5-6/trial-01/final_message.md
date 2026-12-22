`open()` now migrates to version 3, and a power failure or disk error at any point leaves you with either the old configuration or the new one, never a mix. The code builds without warnings, and all tests pass, also with AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything.

## What changed
- **Migration:** it writes and syncs all the new files first. It then puts `<name>.bak` and `<name>.limits` in place, and replaces `<name>` last. If interrupted, it starts over from the untouched original.
- **`save()`:** it prepares both files, then makes the save count with a single rename. If it's interrupted after that, the next call finishes it using only renames, so a full disk can't block recovery.
- **`rollback()`:** it restores the original and makes sure that is on the disk before removing anything version 3 still needs.
- **Bugs fixed along the way:**
  - Disk errors and short writes were ignored when saving.
  - Large timeouts overflowed during migration.
  - Bad `speed_mm_s` or `timeout_ms` values in version 2 files weren't rejected.
  - Version numbers above 1000000 were reported as too new instead of corrupt.
- **Tests:** `tests/faulty_fs.hpp` simulates disk errors, short writes and power failures. `tests/test_config_v3.cpp` uses it to put an error and a power cut at every step, and also runs 20,000 random chains of calls. I removed each sync in turn to check the tests notice; they do, except for two I kept as extra safety.
- **README:** it now describes the files on the machine.

## Decisions the ticket doesn't settle
1. **Old backup and a failed migration:** if `<name>` is still a valid version 1 or 2 file, `rollback()` keeps it and only removes the backup, the limits and the temporary files. Otherwise a stale `.bak` could overwrite the current configuration.
2. **Conflicting names:** if an old file already contains the name a setting would get (such as both `timeout` and `timeout_ms` in version 1), `open()` returns `kCorrupt` and changes nothing. Migrating would either create a duplicate key or drop a line.
3. **`save()` without a loaded configuration:** it returns `kNotFound` and writes nothing. This covers saving before `open()`, after a failed `open()`, and after a rollback.
4. **Settings the format can't hold:** `save()` returns `kCorrupt` and writes nothing, for example if a value contains a newline.
5. **Settings in the wrong file:** in version 3, a `limit.` setting in `<name>`, or any other setting in `<name>.limits`, is kept but not used.
6. **Failed cleanup:** if the new contents are in place but the last sync or cleanup step fails, the call returns `kIoError`.
7. **Unreadable files:** a file that is listed but can't be read gives `kIoError`, not `kNotFound`.