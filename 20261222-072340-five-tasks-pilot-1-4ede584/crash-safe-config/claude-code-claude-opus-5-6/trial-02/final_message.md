I've implemented CFG-57: `open()` now migrates to version 3 with a backup, `rollback()` exists, and power failures or disk errors leave a complete file. The code builds without warnings, and the existing and new tests pass, also with the sanitizers on.

## What changed
- **Migration:** versions 1 and 2 each convert directly to version 3. Values are scaled in 64 bits, because the old timeout conversion overflowed above about 4.29 million seconds. Version 2's `timeout_ms` is now checked too.
- **Writing:** `<name>` is never overwritten in place. The new contents go to `<name>.tmp`, are synced, and then replace the file in one rename. `<name>.bak` is written the same way and is on the disk before `<name>` changes.
- **After an interrupted or failed call:** `open()` and `save()` first sync the directory and remove leftover temporary files. A later `kOk` therefore holds even if the call before it failed.
- **Rollback:** it's a single rename, so it also works on a full disk.
- **Tests:** `tests/faulty_fs.hpp` simulates power cuts and errors as harshly as `fs.hpp` allows. `tests/test_config_migration.cpp` tries a power cut after every operation, a second one during recovery, and an error at every operation. Removing individual syncs, error checks or the backup step each made these tests fail.

I also updated `README.md` and the header comments.

## Decisions the ticket doesn't settle
1. **`open()` returns `kIoError` during a migration:** the settings are still loaded, so the machine can run on a full disk. The next `open()` or `save()` finishes the migration. `save()` makes the backup first if the file still has an old version.
2. **`save()` with nothing loaded or set:** it returns `kIoError` instead of writing an empty file.
3. **`rollback()` uses whatever `.bak` is there:** if a migration failed before making its own backup, that is the one from an earlier migration, and it replaces the current file.
4. **Retrying `rollback()`:** if only its last sync failed, the retry returns `kNotFound` because the backup has already moved back. By then the restored file is safely on the disk.
5. **Duplicate keys:** a version 1 file can already contain an unknown line such as `timeout_ms=…`. It stays as it is, so the key then appears twice, and `get()` returns the first one.

## Existing behavior I left alone
- A version above 1000000 gives `kTooNew`, although `docs/format.md` would make it corrupt.
- A store that starts without a file doesn't add a `version=` line itself.