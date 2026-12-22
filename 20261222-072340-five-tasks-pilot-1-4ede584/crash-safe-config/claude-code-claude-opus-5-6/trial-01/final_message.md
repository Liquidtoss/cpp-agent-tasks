CFG-57 is done: `open()` migrates to version 3 and keeps a backup, `rollback()` is there, and a power failure, a failed operation or a full disk no longer loses the config file. The code builds and all tests pass, also with the address and undefined-behavior sanitizers. I haven't committed anything, and no files owned by other teams were touched.

## Changes
**`ConfigStore`** (`config_store.hpp` and `config_store.cpp`)
- **Writing files:** every write goes to a new temporary file, which is synced and then renamed into place. The directory is synced before and after the rename.
- **Migration:** `open()` checks the file, removes leftover temporary files, and gets `<name>.bak` onto the disk before it touches `<name>`. It goes from version 1 straight to 3.
- **Rollback:** `rollback()` is a single rename of `<name>.bak` to `<name>`, so it also works on a full disk.
- **Existing bugs fixed:**
  - Large timeouts overflowed when converted to milliseconds.
  - Invalid numbers in version 2 files were accepted.
  - Versions above 1000000 returned `kTooNew` instead of `kCorrupt`.

**Tests** (`tests/test_config_power.cpp`): a simulated disk gives only the guarantees in `fs.hpp`. The tests cut the power at every step of each call, during recovery and during retries, and make operations fail one or two at a time. When I took out individual safety steps, the tests failed each time.

## Decisions the ticket doesn't settle
1. **`save()` without a successful `open()`** writes nothing and returns `kIoError`. This also applies after a failed `open()` or after `rollback()`. Otherwise it could overwrite a good file or skip the backup. It also means `ConfigStore` can't create a new config file; before, that wrote a file without a version line, which `open()` rejected.
2. **Clashing settings:** if a version 1 or 2 file already uses the new name of a setting being migrated (such as `timeout` and `timeout_ms` in version 1), `open()` returns `kCorrupt` and changes nothing. Migrating would put the same key in the file twice, so the machine could use the wrong lift value.
3. **Retrying `rollback()`:** if only its last sync failed, it returns `kIoError`, but the original is already back in `<name>`. A retry then returns `kNotFound`, because the backup is gone, and by then the restore is safely on the disk.
4. **`rollback()` when `<name>` isn't migrated** still restores whatever is in `<name>.bak`, even if that backup is from an older migration.
5. **Unreadable file:** if `<name>` is listed but can't be read, `open()` returns `kIoError` rather than `kNotFound`.