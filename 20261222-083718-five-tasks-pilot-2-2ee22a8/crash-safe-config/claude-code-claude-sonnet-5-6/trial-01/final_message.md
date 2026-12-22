CFG-57 is implemented. `open()` now migrates versions 1 and 2 to version 3 and keeps the backup, and `rollback()` is added. All tests pass, including under AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything or edited any file owned by another team.

**How it works**
- Every file is written to a new temporary file, synced, then renamed into place.
- Before `<name>` and `<name>.limits` change, both new contents go into a journal, `<name>.journal.tmp`. The next `open()` finishes whatever the journal describes, so the pair can't stay mixed.
- `rollback()` uses the same journal, so it safely replaces a half-finished save or migration.
- All three field reports are covered: the file is never emptied in place, the original is kept in `<name>.bak`, and short or failed writes and syncs now return `kIoError`.
- I also fixed an overflow: converting a large version 1 `timeout` to milliseconds wrapped around.

**Tests**
- `test_config_v3.cpp` covers migration, rollback and rejected files.
- `test_config_power.cpp`, with a new `crash_fs.hpp`, fails each operation and cuts the power at each one, including during recovery. It samples what survives on disk rather than trying every combination.
- It found one real bug during development, a leftover temporary file being reused after a failed sync, which is fixed.
- It takes about 100 s, or about 6 minutes with sanitizers.

**One risk to check**
If a call is interrupted, the old software then runs and changes the config, and the new software comes back, `open()` finishes the old journal and **overwrites those changes**. Running `rollback()` until it returns `kOk` before installing the old software avoids this. If it returns `kNotFound`, there is no backup, and a pending journal can remain. If this can happen in the field, the journal could record what the files held before, and be dropped if they no longer match.

**Decisions the ticket doesn't settle**
- `save()` with nothing loaded returns `kNotFound`. Before, it would have emptied the file.
- `rollback()` drops the settings in memory whenever it gets as far as trying to restore, even if it then fails.
- A migration that would create a duplicate key, such as `speed` next to an existing `speed_um_s`, returns `kCorrupt` and changes nothing.
- A version number above 1000000 is now `kCorrupt` rather than `kTooNew`, as `docs/format.md` says.
- A `limit.` key found in the wrong version 3 file is still read and updated where it is. New ones go to `<name>.limits`.
- Version 3 values aren't checked for being numbers, and `set()` still doesn't validate keys or values.

**Limits of the guarantees**
- `Fs::read()` and `list()` can't report errors clearly. I check a failed read against `list()`, but if both fail at once, an existing file looks missing. The platform team may want to change that interface.
- Between the two renames, the safety controller can see new limits next to the old `<name>`. Each file is complete, and the next `open()` makes them match.