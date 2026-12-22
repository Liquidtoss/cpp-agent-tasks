`ConfigStore` now upgrades to version 3, keeps the original in `<name>.bak`, and has `rollback()`. The code builds without warnings, and all tests pass, including under the address and undefined-behaviour sanitizers. I haven't committed anything, and no file owned by another team was changed.

## What changed
- **Changing both files together** (`src/config_store.cpp`):
  - Both new files are written and synced under temporary names, then a small marker file is created.
  - Once the marker is on the disk, the change is certain to happen. This call, or the next one, renames the files into place and removes the marker.
  - Finishing an interrupted change only renames and removes files, so a full disk can't block it.
- **Migration:**
  - The backup is on the disk before anything else changes.
  - Versions 1 and 2 each go straight to version 3.
  - Large timeouts no longer overflow.
  - Version numbers above 1000000 now count as corrupt, as `docs/format.md` says.
- **`rollback()`** first finishes any interrupted change, then renames the backup over `<name>`, and only then removes the limits file.
- **Tests:**
  - `tests/faulty_fs.hpp` simulates errors and every disk state that `fs.hpp` allows after a power failure.
  - `test_config_faults.cpp` fails every operation of `open()`, `save()` and `rollback()`, including repeated power failures during recovery.
  - `test_config_v3.cpp` covers the format, full disks, leftover files and rollback.
  - I also broke the code in 15 ways. The tests caught 14; the last was a directory sync that a later one makes redundant.
- **README:** it now mentions the new behaviour and the test helper.

## Decisions the ticket doesn't settle
1. **`save()` without a loaded configuration:** if the files exist but `open()` hasn't succeeded, or `rollback()` has just run, `save()` returns `kIoError` and writes nothing. Otherwise it could overwrite the original without a backup. If there is no file yet, `save()` creates a new configuration.
2. **Settings that don't fit the format:** if a key or value contains a newline, for example, `save()` returns `kCorrupt` and writes nothing.
3. **`set("version", …)` is ignored**, because it could make the file unreadable.
4. **Unreadable files:** a file that is listed but can't be read gives `kIoError`, not "missing".
5. **Error during cleanup:** `open()` and `save()` can return `kIoError` even though the new configuration is already in place. Calling again finishes the job.
6. **Old backups:** `rollback()` always restores the `<name>.bak` it finds. If a version 1 or 2 file was put back by hand next to an old backup, and the next upgrade fails before replacing that backup, `rollback()` restores the old backup over the current file. The ticket asks for this literally, but the current file is lost, so please check that it's what you want.