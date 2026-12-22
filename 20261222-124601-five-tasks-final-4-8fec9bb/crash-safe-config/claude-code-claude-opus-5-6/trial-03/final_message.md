CFG-57 is implemented: `ConfigStore` migrates to version 3, and a power failure or disk error leaves either the old or the new configuration. The code builds without warnings, and all tests pass, both normally and with the sanitizers. Nothing is committed yet, and I didn't touch any file owned by another team.

## What changed
- **Migration:** it writes `<name>.bak` and `<name>.limits` first, then switches over by renaming the new `<name>` into place. It converts directly from version 1 or 2 to 3. The old code overflowed on large timeouts; that is fixed.
- **`save()`:** both new files are written in full, then one rename decides the save. If the power fails after that, `open()` finishes the job using only renames and removals, so a full disk can't block it.
- **`rollback()`:** renames `<name>.bak` over `<name>`, so it needs no disk space.
- **Errors:** every write, sync, rename and removal the result depends on is now checked.

## Tests
- **`test_config_v3.cpp`** covers the format, the backup, rollback and needless writes.
- **`test_config_faults_*.cpp`** cut the power or cause an error at every operation that can report one. They do the same in the call that follows a failure, and check every disk state `fs.hpp` allows.
- **Do the tests catch mistakes?** I removed each sync and several other safeguards one at a time, and each removal made a test fail.
- **Run time:** about 20 s with `ctest -j3`, or about 100 s with the sanitizers.

## Decisions the ticket doesn't settle
1. **Saving without a successful `open()`:** `save()` returns `kIoError` if a configuration exists that wasn't loaded, or if `<name>` on the disk is no longer version 3. If there is no configuration, it creates one.
2. **Unreadable settings:** `save()` returns `kCorrupt` and writes nothing if `set()` was given something the format can't hold, such as a value with a line break.
3. **Settings after a failed migration:** if the migration fails with `kIoError`, `get()` still returns the migrated settings, as before.
4. **Failed cleanup:** if only the last cleanup or sync fails, the call returns `kIoError`, even though the new configuration may already be in place.
5. **Older backup:** if a migration fails before replacing an older `<name>.bak`, `rollback()` restores that older file, as the ticket literally says.
6. **Unreadable files:** a file that is listed but can't be read gives `kIoError`, not `kNotFound`.
7. **Version numbers above 1000000** are now `kCorrupt` instead of `kTooNew`, following `docs/format.md`.
8. **Name clashes:** if an old file already has an unknown setting with a version 3 name, such as `speed_um_s`, both lines are kept and the first one counts.
9. **Limits in the wrong file:** in version 3, a `limit.` line in `<name>` is kept but not used.