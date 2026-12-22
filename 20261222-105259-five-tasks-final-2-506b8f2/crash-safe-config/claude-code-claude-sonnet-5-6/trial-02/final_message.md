`ConfigStore` now writes version 3 and handles all three field reports. It builds, and all tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I didn't edit any file owned by another team, and I haven't committed anything.

**Changes**
- **No in-place writes:** every file is written to a temporary file, synced, renamed over the target, and the directory synced. Short writes and errors are now checked.
- **Migration:** it writes `<name>.bak`, then `<name>.limits`, then `<name>`. Old versions ignore the limits file, so the last rename is the moment the configuration changes.
- **`save()`:** a journal (`<name>.commit.tmp`) holds the old and new contents of both files. If a save is interrupted, the next `open()` or `save()` finishes it.
- **`rollback()`:** added as described.
- **Existing bug fixed:** converting a large `timeout` to milliseconds overflowed.

**Tests**
- `tests/test_config_v3.cpp` covers migration, rollback, corrupt files and needless writes.
- `tests/test_config_faults.cpp` cuts the power and injects failures into `open()`, `save()` and `rollback()`. It uses a stricter simulated disk in `tests/crash_fs.hpp`.
- These tests caught a real bug in my first version: one failed read during `save()`, followed by a power cut, could leave the two files mismatched. It's fixed.
- This is a simulation, so it hasn't been tried on the machine's disk.

**Decisions the ticket doesn't settle**
1. **Files changed after an interrupted save:** if the settings in either file now match neither the old nor the new ones (say old software saved `<name>`), the journal is discarded and the files stay as they are. This avoids overwriting newer changes, but the two files may then be from different saves.
2. **Comments added after an interrupted save:** recovery keeps them in a file that already has the new settings. In a file that still has the old settings, they are lost when it is updated.
3. **Name collisions:** if a setting to be renamed already exists under its new name (e.g. `speed` and `speed_um_s` in version 1), `open()` returns `kCorrupt` and changes nothing. That machine needs a manual fix.
4. **`save()` without a loaded configuration:** before a successful `open()`, or after `rollback()`, it returns `kIoError` and writes nothing. Previously it could overwrite the file with an empty one.
5. **Version numbers above 1000000:** these are now `kCorrupt` rather than `kTooNew`, following `docs/format.md`.
6. **Missing file:** `open()` and `rollback()` also sync the directory before returning `kNotFound`, and return `kIoError` if that fails. `read()` and `list()` can't report errors, so a failed disk would otherwise look empty.

**Still open:** `set()` doesn't validate its input, as before. A newline in a value, an `=` in a key or the key `version` can make `save()` write a file that is wrong or won't open. Since `set()` can't return an error, I'd suggest having `save()` reject such lines; I can add that if you like.