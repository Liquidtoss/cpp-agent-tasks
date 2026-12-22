Version 3 is in. It builds, and the existing test plus my new ones pass with g++, with clang, and under AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team.

**The three field reports**
- **Empty file after a power failure:** no file is written in place any more. New contents go to a temporary file, which is synced and then renamed over the old one.
- **Original gone:** the migration puts `<name>.bak` safely on disk before touching `<name>`, and `rollback()` restores it.
- **Success on a full disk:** write, sync, rename and directory-sync errors now return `kIoError`, and short writes are continued.

**Keeping the two files consistent**
- **Migration:** it writes `.bak`, then `.limits`, then `<name>`. Until that last step, the file is still version 1 or 2, so `.limits` is ignored.
- **Saving both files:** `save()` writes both new versions to temporary files, then creates a marker, `<name>.commit.tmp`. If it's interrupted after that, the next call finishes it.

I also fixed an existing overflow when converting large timeouts to milliseconds.

**Tests**
`tests/test_migration.cpp` covers behavior. `tests/test_faults.cpp` cuts the power or fails one operation at each step of each kind of call, and checks the resulting disks. It passes, and it fails as expected when I remove a sync or the backup. It's a simulation based on the comments in `fs.hpp`, not a test on the machine's disk.

**Decisions the ticket doesn't settle**
1. **Conflicting keys:** if a file has both an old key and the key it would become (such as `speed` and `speed_um_s` in version 1), `open()` returns `kCorrupt` and changes nothing. Migrating would create a duplicate key.
2. **Version numbers above 1000000:** these now return `kCorrupt` instead of `kTooNew`, following `format.md`.
3. **Nothing loaded:** `save()` returns `kNotFound` and writes nothing, so it can't produce an empty file. `set()` does nothing. This applies before `open()`, after a failed `open()` and after `rollback()`.
4. **Invalid settings:** `set()` silently ignores anything the format can't hold, such as a newline in a value, and the key `version`.
5. **`save()` after a failed `save()`:** it first finishes the earlier one if that had reached the marker. A power cut just then can leave the earlier call's values on disk, which is a slightly loose reading of rule 4.
6. **Stale marker:** if `<name>` is no longer version 3, an unfinished save is discarded, so it can't overwrite a file that someone restored by hand.
7. **Read and list errors:** `read()` and `list()` can't report errors, so I compare one against the other. A file that is listed but unreadable gives `kIoError`.

**One risk to check:** `rollback()` restores whatever is in `<name>.bak`, as the ticket says. If someone put an old `.bak` there by hand, or one survives from an earlier upgrade, it will overwrite a newer version 1 or 2 file. If that can happen in the field, `rollback()` should probably refuse when `<name>` isn't version 3.