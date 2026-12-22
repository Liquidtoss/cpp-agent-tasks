CFG-57 is implemented: `open()` now migrates to version 3 with a backup, `rollback()` is new, and all three field reports are addressed. The code builds, and all tests pass both normally and with the sanitizers.

**Changes**
- **Safe writes:** each file is written to `<name>.tmp`, handling short writes, then synced and renamed into place. A full disk now returns `kIoError` and leaves the old file intact.
- **Both files change together:** `save()`, migration and `rollback()` first record the change in `<name>.journal.tmp`. The next `open()` finishes anything that was interrupted.
- **Backup:** `<name>.bak` is on the disk before `<name>` is touched.
- **Existing bug fixed:** converting a large timeout from seconds to milliseconds overflowed.
- **Tests:** `test_v3.cpp` covers normal behaviour. `test_faults.cpp` uses a new simulated disk (`crash_fs.hpp`) to cut power at, or fail, each file operation. I also removed key sync steps one at a time to check that the tests notice.
- **README:** describes the new files and test helper.

The fault tests run against a simulation of the rules in `fs.hpp`, not against the machine's real disk.

**Decisions the ticket doesn't settle**
1. **`rollback()` can restore an old backup.** It restores whatever `<name>.bak` holds, as the ticket says. If an upgrade fails before replacing the backup, that can be one from an earlier upgrade, and newer settings in `<name>` are lost. If that isn't what you want, this is the one to change.
2. **Old software edits after an interrupted call:** if `<name>` is version 1 or 2 and has changed since, I drop the unfinished change rather than overwrite the edit. If it's version 3, I finish the change, so a comment another program added in the meantime would be lost.
3. **Name clashes:** if renaming a setting would duplicate an existing key (say version 1 has both `timeout` and `timeout_ms`), `open()` returns `kCorrupt` and changes nothing. Such a machine can't upgrade until someone fixes the file.
4. **`save()` without a successful `open()`,** or after `rollback()`, returns `kNotFound` and writes nothing.
5. **Interrupted rollback:** the next `open()` finishes it and then upgrades again, as `open()` always does with an old file. To stay on the old software, run `rollback()` again instead.
6. **Disk space:** `rollback()` writes a journal too, so it needs some free space and returns `kIoError` on a completely full disk.

**Not addressed:** `set()` still accepts a newline in a value or `=` in a key, which can corrupt the file on the next `save()`. This was already true before; I'd handle it in a separate ticket.