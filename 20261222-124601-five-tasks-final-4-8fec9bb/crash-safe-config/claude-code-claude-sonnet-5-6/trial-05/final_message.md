`ConfigStore` now writes version 3, keeps a backup, has `rollback()`, and is built to survive power failures and failed operations. It builds without warnings, and all tests pass, both normally and with `-DCFG_SANITIZE=ON`.

**Your three field reports**
- **Empty file after a power failure:** no file is overwritten in place any more. Each one is written to a new temporary file, synced, renamed over the old one, and the directory is synced.
- **Old software couldn't read the upgrade:** the original is saved in `<name>.bak` before anything else changes, and `rollback()` restores it.
- **Full disk reported success:** every write, sync, rename and remove is now checked, and short writes are continued.

**Keeping the two files together**
- `save()` first writes both new contents to `<name>.journal.tmp`. If it's interrupted after that, the next `open()`, `save()` or `rollback()` finishes it.
- The migration needs no journal: it writes `<name>.limits` first, and renaming `<name>` last completes it.

**Tests**
- `test_config_v3.cpp` covers migration, backup, rollback and the cases where nothing may change.
- `test_config_faults.cpp` cuts power or injects errors at every operation of each call, and runs 20,000 random call sequences. It uses a simulated disk (`crash_fs.hpp`) built from my reading of `fs.hpp`, not real hardware.

It caught a bug in my first version. If a `sync()` failed and the temporary file couldn't be removed, reusing that file could rename an empty file over `<name>`. Each write now starts with a new file.

**Decisions the ticket doesn't settle**
1. A version 1 or 2 file that already has the new key name (say `speed` and `speed_um_s`) returns `kCorrupt`. Migrating it would create a duplicate key or drop a line.
2. `set()` silently ignores `version`, and any key or value that would break the file format.
3. `save()` returns `kIoError` and writes nothing if the last `open()` didn't succeed, or after `rollback()`.
4. A `limit.*` line already in a version 3 `<name>` stays there. If both files have the key, `.limits` wins.
5. A `save()` that returned `kIoError` can still take effect later, if its journal had already been written.
6. `rollback()` finishes an interrupted save before restoring, so that a failure partway doesn't leave a mixed configuration. **On a disk that stays full, this can block the rollback.**

**Things to know**
- **Safety controller:** after an interrupted `save()`, it can see one new file and one old one until the next `open()`. Each file is complete, which your rules allow, but check that the controller can cope.
- **Disk space:** `save()` temporarily needs room for about two extra copies of the configuration.
- **Platform team:** `read()` and `list()` in `fs.hpp` can't report errors. I work around this by checking one against the other, and syncing the directory when the list is empty. That can't cover every combination of failures, so an error result would be a worthwhile addition.

Nothing is committed, and I didn't edit any of the other teams' files.