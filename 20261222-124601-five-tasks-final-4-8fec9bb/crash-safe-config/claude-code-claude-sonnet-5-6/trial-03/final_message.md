`ConfigStore` now writes version 3, and all three field failures are fixed. The build has no warnings, and all tests pass, including with AddressSanitizer and UndefinedBehaviorSanitizer.

**One risk to check first**

`rollback()` restores whatever is in `<name>.bak`, as the ticket says, even if it is old. Suppose an earlier `.bak` is still there, someone has since written a new version 1 or 2 `<name>`, and the next migration fails before replacing the backup. Calling `rollback()` then overwrites the newer file with the old one, and it is lost. If you'd like, `rollback()` could leave `<name>` alone when it isn't version 3. I didn't do that because it departs from rule 3.

**Changes**
- **Writing:** nothing is overwritten in place. New contents go to a temporary file, are synced and then renamed. Write and sync errors now return `kIoError`.
- **Two files together:** a journal, `<name>.journal.tmp`, holds both new contents and is on disk before either file changes. The next `open()` or `save()` finishes an interrupted change.
- **Rollback:** it only renames and removes files, so it works on a full disk.
- **Migration:** also fixes an overflow when converting a large `timeout` to milliseconds.

**Tests**
- `test_config_v3.cpp` covers migration, rollback and refused files.
- `test_config_faults.cpp` cuts the power or injects a failure at each file operation of `open()`, `save()` and `rollback()`, including after unfinished changes.
- `sim_fs.hpp` is the simulated disk. It follows the comments in `fs.hpp`, but nothing was tested on the real machine.

**Decisions the ticket doesn't settle**
1. If migration would create a duplicate key (for example both `speed_mm_s` and `speed_um_s`), `open()` returns `kCorrupt` and changes nothing.
2. A version above 1000000 is now `kCorrupt` rather than `kTooNew`, following `docs/format.md`.
3. `set()` refuses keys or values that would break the file, including the key `version`. The next `save()` then returns `kCorrupt` until you `open()` again.
4. `save()` returns `kNotFound` without a successful `open()`, after `rollback()`, or if `<name>` has been deleted.
5. If other software has changed `<name>` since an interrupted change, the journal is discarded and that newer file wins.
6. A `limit.` key in `<name>`, or any other key in `<name>.limits`, is kept but ignored.
7. After an interrupted `rollback()` that had already restored the original, the next `open()` migrates it again.
8. `save()` writes nothing if the files already match.

**For the platform team:** `Fs::read()` and `Fs::list()` can't report errors; a failure looks like a missing file or an empty directory. I cross-check them, but if both keep failing while `sync_dir()` works, `open()` still returns `kNotFound` instead of `kIoError`.