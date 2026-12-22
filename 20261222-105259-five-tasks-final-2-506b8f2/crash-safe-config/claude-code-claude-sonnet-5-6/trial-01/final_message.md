CFG-57 is done: `open()` now migrates to version 3, and `rollback()` is added. The build passes, and the existing test and my new ones pass, also with AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything.

**The three field reports**
- **Empty file after a power failure:** no file is written in place any more. New contents go to a temporary file, which is synced and then renamed over the old one.
- **Original gone:** the migration puts `<name>.bak` on disk before it touches `<name>`. `rollback()` renames it back, which needs no free space.
- **False success on a full disk:** every write, sync and rename is checked, and short writes are continued.

**Changing both files together:** both new files are written and synced, then a marker file records that the change is committed, then they are renamed into place. If this is interrupted after the marker, the next `open()` or `save()` finishes it; before the marker, the old configuration stays.

I also fixed an overflow in the old migration, where large `timeout` values wrapped around when converted to milliseconds.

**Tests:** `tests/crash_fs.hpp` is a new fake disk that follows the rules in `fs.hpp`. The tests cut the power or fail an operation at each step of migrate, save and rollback. They caught one flaw in my first version: a power cut could leave a version 3 `<name>` with no limits file. It is a model of the disk, so it doesn't replace a power-pull test on a real machine.

**Decisions the ticket doesn't settle**
1. **Order of the two files:** the limits are put in place, and synced, before `<name>`. After a power cut during a save, the safety controller can still see new limits beside old settings until the next `open()`.
2. **Another program writes `<name>` after an interrupted change:** for example, the old software after a downgrade. The unfinished change is then discarded, so it doesn't overwrite that program's work.
3. **Name clash during migration:** a file with both `speed` and `speed_um_s` (or a similar pair) returns `kCorrupt` and is left untouched, because migrating it would create a duplicate key. The machine won't load such a file until someone fixes it.
4. **`save()` with nothing loaded:** before a successful `open()`, or after `rollback()`, it returns `kNotFound` and writes nothing. Before, saving without loading would have emptied the file.
5. **Version above 1000000:** this now returns `kCorrupt` instead of `kTooNew`, following `docs/format.md`.
6. **Cleanup failure in `save()`:** if the new settings are safely on disk and only removing the marker fails, it returns `kOk`. The next call cleans up.

**Limits of what's covered**
- `Fs::list()` has no way to report an error, so the code has to trust it.
- I assumed that after a failed `sync_dir()`, a later successful one still covers the earlier changes. `fs.hpp` reads that way, but the platform team could confirm it.
- `set()` still accepts keys or values that would make the file corrupt, such as ones containing a newline. That predates this ticket and is worth a separate one.