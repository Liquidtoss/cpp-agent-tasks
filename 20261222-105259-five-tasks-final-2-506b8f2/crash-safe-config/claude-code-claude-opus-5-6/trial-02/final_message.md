CFG-57 is done: the upgrade to version 3, the backup, `rollback()` and power-failure-safe saving all work. The code builds without warnings, and all tests pass, also with AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything and didn't touch the files owned by other teams.

## Changes
- **Changing two files together** (`src/config_store.cpp`): both new files are written to temporary files and synced first. Renaming the new `<name>` into place is the commit, and the new limits are renamed in after it. If the power fails, the next `open()` finishes a committed change and discards anything else. A comment at the top of the file explains this.
- **Migration:** versions 1 and 2 go straight to version 3. The backup is on the disk before `<name>` changes. This also fixes an old bug where large timeouts overflowed.
- **`rollback()`** renames the backup into place instead of copying it, so it also works on a full disk.
- **Tests:** `tests/crash_fs.hpp` simulates power failures and errors using only the guarantees in `fs.hpp`. `tests/test_config_v3.cpp` interrupts each kind of call at every operation, including during recovery and after an earlier error.
- **Check of the tests:** I removed 13 safety steps from the code one at a time, and the tests caught 12. The other is an extra directory sync at the start of `rollback()`, which I kept as a precaution.
- **README:** I updated the file descriptions.

## Decisions the ticket doesn't settle
- **`save()` without a successful `open()`:** it returns `kIoError` if `<name>` exists, so it can't overwrite a file it never loaded. This also applies after `rollback()` or a failed `open()`. If there is no file, it creates a new version 3 configuration.
- **Unreadable settings:** `save()` returns `kCorrupt` and writes nothing if `set()` was given something `open()` couldn't read back, such as a value with a line break.
- **`rollback()` before a migration:** it restores whatever `<name>.bak` holds, even if that is from an earlier migration.
- **Failed cleanup in `rollback()`:** it returns `kIoError` if the original is back but a leftover file couldn't be removed.
- **Name clashes:** if an old file already has an unrelated setting with a version 3 name (such as `speed_um_s` next to `speed`), both lines are kept. `get()` then returns the first one, which could be the wrong speed, so check whether any machine has this.
- **Misplaced settings in version 3 files:** a `limit.` line in `<name>`, or any other setting in `<name>.limits`, is kept, but `get()` doesn't see it.
- **Version numbers above 1000000** are now `kCorrupt`, as `docs/format.md` implies, not `kTooNew`.