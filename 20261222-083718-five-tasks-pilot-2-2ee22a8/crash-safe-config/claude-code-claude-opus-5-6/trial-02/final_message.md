CFG-57 is done: `open()` migrates version 1 and 2 files to version 3, and `rollback()` undoes it. A power failure or disk error at any point leaves either the old or the new configuration, never a mix. The code builds without warnings, and all tests pass in both a normal and a sanitizer build. I haven't committed anything or touched any file owned by another team.

## How it works
- **Writing files:** new contents go to a temporary file, are synced, and only then get renamed into place. Short writes, full disks and failed syncs all return `kIoError`.
- **Migration:** `.bak` and `.limits` are on the disk before `<name>` is replaced. That last rename completes the migration.
- **`save()`:** a small journal file (`<name>.journal.tmp`) makes both files change together. Finishing an interrupted save only takes renames and a remove, so it also works on a full disk.
- **`rollback()`:** it renames `.bak` over `<name>` in one step, which also cancels any unfinished save.
- **Old bugs fixed:** large `timeout` values overflowed during the version 1 migration, and version numbers above 1000000 were reported as too new instead of corrupt.

## Tests
- `tests/test_config_v3.cpp` covers the format, backup and rollback.
- `tests/test_config_crash.cpp` cuts the power or causes an error at each file operation, including during recovery and in calls that follow a failed one. It uses a new simulated disk, `tests/crash_fs.hpp`.
- **Test strength:** I disabled the syncs and other safety steps one at a time, 21 changes in all, and the tests caught 20. The other is an extra sync in the migration that a later one also covers; I kept it.

I also described the new files in the README.

## Decisions the ticket doesn't settle
1. **Rollback with an older backup:** if a migration fails before replacing an existing `.bak`, `rollback()` restores that older file over the current one. That is what the ticket literally says, but please confirm it's what you want.
2. **Name conflicts:** if an old file already has a line with the new name (for example both `speed` and `speed_um_s`), `open()` returns `kCorrupt` and changes nothing.
3. **`save()` without loaded settings:** it returns `kIoError` if `<name>` exists but this store hasn't loaded it, or if it's no longer a valid version 3 file. If `<name>` doesn't exist, it creates a new configuration.
4. **`set("version", …)`** is ignored.
5. **Misplaced limits:** a `limit.` line in a version 3 `<name>` is kept, but `get()` only looks for limits in `.limits`.
6. **Read errors:** if a file is listed but can't be read, the call returns `kIoError`, not `kNotFound`. `Fs::list()` can't report errors, so a failure there goes unnoticed.