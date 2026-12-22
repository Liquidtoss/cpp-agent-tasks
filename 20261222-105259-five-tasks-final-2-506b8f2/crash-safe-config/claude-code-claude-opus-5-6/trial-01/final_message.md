Everything is built and checked, so here is the summary.

CFG-57 is done. `open()` migrates versions 1 and 2 to version 3, `rollback()` exists, and errors or power failures no longer lose the configuration. All three test programs pass, including the unchanged `test_config_basic`, also under AddressSanitizer and UndefinedBehaviorSanitizer.

## What changed
- **Migration:** it writes and syncs the backup and both new files first. `<name>` is replaced last, in one step, so the original stays valid until then.
- **`save()`:** it writes both new files, then creates a small marker file, `<name>.commit.tmp`, and only then renames the files into place. If the power fails after the marker is on the disk, the next `open()` finishes the renames. All steps that write data come before the marker, so a full disk normally fails the save while the old configuration is intact.
- **`rollback()`:** it renames `<name>.bak` onto `<name>`, so it doesn't need to write a new copy. The limits and temporary files are removed once that is on the disk.
- **Old bugs fixed:**
  - Large version 1 timeouts no longer overflow.
  - Version 2 values are now checked.
  - Version numbers above 1000000 are corrupt, as the format says.
- **Tests:**
  - `test_config_v3.cpp` covers normal behaviour.
  - `test_config_faults.cpp` fails or cuts the power at every write, sync, rename and remove, in every disk state its simulator models. It caught a real bug in my first version of `save()`, now fixed.
  - The simulator is `tests/sim_fs.hpp`, which I also added to `README.md`.

## Decisions the ticket doesn't settle
1. **Older `<name>.bak`:** if it differs from the original, the migration deletes it before writing the new one. Otherwise a failed migration followed by `rollback()` would restore the older configuration. If the migration then fails, there may be no `<name>.bak`, but `<name>` is still the original.
2. **`save()` without a loaded configuration:** it returns `kIoError` and writes nothing, for example after a failed `open()` or a `rollback()`. This means `ConfigStore` can't create a first configuration; before, it wrote a file without a version line. After a failed `open()`, `get()` finds nothing.
3. **Invalid input to `set()`:** if a setting can't be stored, such as a value with a newline or another `version`, `save()` returns `kCorrupt` and writes nothing.
4. **Name already taken:** if a version 1 or 2 file already contains the new name of a setting being migrated (`speed_um_s`, or `timeout_ms` in version 1), it is `kCorrupt`, because keys must be unique.
5. **Setting in the wrong version 3 file:** it is read and changed where it is, not moved.
6. **Sync or cleanup errors:** `open()` returns `kIoError` if it can't sync or clean up, even if the files were readable. `save()` and `rollback()` do the same, even if the new contents are already in place.