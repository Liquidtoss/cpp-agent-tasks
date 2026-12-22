CFG-57 is implemented: the store now reads and writes version 3 as two files, keeps a backup and has `rollback()`. The code builds, and the existing tests and the new ones pass, including under AddressSanitizer and UndefinedBehaviorSanitizer. Nothing is committed, and I didn't edit any file owned by another team.

**Field reports**
- **Empty file after a power failure:** files are now written under a temporary name, synced, then renamed into place.
- **Old software can't read the upgrade:** the original is kept in `<name>.bak`, and `rollback()` restores it by renaming, so it works on a full disk. Nothing calls `rollback()` yet, so whatever removes the new software has to call it first.
- **Half a file reported as success:** short writes are completed, and every write, sync and rename is checked.

**How the two files change together**
- **Migration:** it writes `<name>.bak`, then `<name>.limits`, then `<name>`. Until that last step the old `<name>` still holds everything.
- **`save()`:** it writes both new files as temporaries, then creates a marker, `<name>.commit.tmp`. If it is interrupted after that, the next `open()` finishes it without needing disk space.

**Tests**
`tests/test_config_faults.cpp` makes each file operation fail, or cuts the power there, for migration, save, rollback and recovery. It uses a stricter test disk, `tests/faulty_fs.hpp`. I removed some of the syncs one at a time to check that the tests notice.

**Decisions the ticket doesn't settle**
1. **A failed `save()` can still take effect.** If it fails after the marker is created, the next `open()` applies the new settings. Until then, the safety controller can see one new file and one old one.
2. **Key clashes are refused.** If a version 1 or 2 file already has the key a setting would be renamed to (say `speed` and `speed_um_s`), `open()` returns `kCorrupt` and changes nothing. Migrating would mean duplicating or dropping a line.
3. **Only the file's own version counts.** In a version 1 file, a line called `speed_mm_s` is treated as an unknown setting and left alone.
4. **`save()` with nothing loaded** (before a successful `open()`, or after `rollback()`) returns `kNotFound` and writes nothing.
5. **Version numbers above 1000000** are now `kCorrupt`, as `docs/format.md` says, instead of `kTooNew`.
6. **Read errors:** `read()` returns the same result for a missing file and a failed read, so I check `list()` to tell them apart. This assumes a failed `list()` returns nothing; the platform team should confirm that, since `fs.hpp` doesn't say.

**Not fixed (this predates the change)**
`set()` accepts keys and values containing a newline, keys containing `=`, and empty keys. `save()` then reports success but can write a file that won't open or reads back differently. I'd reject these in a follow-up, which needs a decision on how to report it, because `set()` returns nothing.