CFG-57 is done: `open()` now migrates version 1 and 2 files to version 3, and `rollback()` restores the original. A power failure, an I/O error or a full disk no longer loses the configuration. The code builds, and all tests pass, also with the address and undefined-behavior sanitizers. I haven't committed anything or touched any file owned by another team.

## How it works
- **All writes:** each new file is written under a `.tmp` name, synced and then renamed, so the real names only ever hold complete files. Short writes and errors are now noticed.
- **Migration:** the backup goes in place first, then the limits, then `<name>`. Version 1 goes straight to version 3. Large timeouts no longer overflow, which they did before.
- **`save()`:** it writes both files as temporary files, then commits them together with one rename. If it's interrupted after that, `open()` finishes the job using only renames and removes, so that works on a full disk too.
- **`rollback()`:** one rename restores the original and removes the backup, so it needs no disk space.

## Tests
- **`tests/test_config_migration.cpp`** checks exact file contents and the files `open()` must refuse.
- **`tests/test_config_power.cpp`** stops sequences of calls at every operation, with and without earlier errors, and checks each disk state `fs.hpp` allows. It takes about 12 seconds.
- **`tests/crash_fs.hpp`** is the simulated disk behind both; I added it to the README.
- **Do the tests catch bugs?** I removed 13 safeguards one at a time, and the tests caught 10. The other three are extra directory syncs that the tests don't show to be necessary; I kept them as a precaution.

## Decisions the ticket doesn't settle
1. **Key conflicts:** if an old file already has an unknown setting with the new name (say `speed` and `speed_um_s` in version 1), `open()` returns `kCorrupt` and changes nothing. Migrating would create a duplicate key for a safety-relevant value.
2. **After a failed `open()`, no settings are loaded,** and `rollback()` clears them too. Otherwise a later `save()` could overwrite a file that doesn't match them. This also means a machine that can't migrate because its disk is full has no settings to read.
3. **`save()` can return `kCorrupt`** and write nothing. This happens when nothing is loaded, or when `set()` produced something unreadable, such as a newline in a value or a changed `version`.
4. **Unreadable files:** if a file is listed but can't be read, `open()` returns `kIoError`, not "missing". I adjusted the comment on `kIoError` to match.
5. **Failed cleanup:** `save()` and `rollback()` return `kIoError` if only the final cleanup fails, even though the new contents are already in place.
6. **A save that returned `kIoError` may still take effect** at the next `open()`, always as a whole.
7. **Bad numbers in version 3 files** aren't rejected, because `docs/format.md` only requires that for versions 1 and 2.