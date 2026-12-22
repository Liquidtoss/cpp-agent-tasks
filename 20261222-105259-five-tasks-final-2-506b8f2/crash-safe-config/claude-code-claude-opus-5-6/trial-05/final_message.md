`ConfigStore` now upgrades to version 3 and follows all the ticket's rules for power failures, errors and full disks. The code builds, and all tests pass, including with the address and undefined-behaviour sanitizers. I didn't edit any file owned by another team, and nothing is committed.

## How it works
- **Writing a file:** it is written to a temporary file and synced, then renamed over the target, with the directory synced before and after the rename. Short writes and every error are handled.
- **Migration:** it writes `.bak`, then `.limits`, then `<name>`. A `.limits` file means nothing next to a version 1 or 2 file, so replacing `<name>` switches the whole configuration in one step.
- **`save()`:** both files first go into one journal, `<name>.journal.tmp`. If the save is interrupted after that, the next `open()` finishes it.
- **`rollback()`:** it puts the original back first, then removes the temporary files, `.limits` and finally `.bak`. It can be repeated until `.bak` is gone.

## Tests
- **`tests/test_config_v3.cpp`** covers the format, backup, rollback and needless writes.
- **`tests/test_config_faults.cpp`** cuts the power or injects an error at every operation, and again during recovery. It uses a new simulated disk, `tests/faulty_fs.hpp`, and takes about 8 seconds, or 27 with sanitizers.
- **Do the tests catch bugs?** I removed syncs, the journal and other safety steps one at a time. The tests caught every removal that breaks a rule.

I also updated the README.

## Decisions the ticket doesn't settle
1. **Old `.bak`:** `rollback()` always restores the `.bak` that is there. If an older `.bak` exists and a migration stops before replacing it, `rollback()` brings back that older file.
2. **Failed `open()` or a `rollback()`:** no settings are loaded afterwards, and `save()` returns `kIoError` until `open()` succeeds. This also means `save()` can't create a configuration from nothing.
3. **`<name>` changed under a running program:** `save()` also refuses with `kIoError` if `<name>` has gone back to another version, because it may be the only copy.
4. **Invalid `set()` input:** if a key or value can't be stored, such as one with a line break, `save()` returns `kCorrupt` and writes nothing.
5. **Unreadable files:** a file that is listed but can't be read gives `kIoError`, not `kNotFound` or `kCorrupt`. If `list()` fails too, the two can't be told apart.
6. **Unknown keys:** a key from another version, such as `speed_mm_s` in a version 1 file, is left untouched. If the file also has `speed_um_s`, migrating `speed` creates a duplicate, and `get()` returns the first.
7. **Limits in the wrong file:** in version 3, `limit.` settings are only read from `.limits`. A stray one in `<name>` is kept but ignored.
8. **Version numbers:** a version above 1000000 is now `kCorrupt`, as `docs/format.md` implies; it used to be `kTooNew`.