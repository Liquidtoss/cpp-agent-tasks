`ConfigStore` now reads, migrates and saves version 3, and has `rollback()`. The code builds, and all tests pass, also with the address and undefined-behaviour sanitizers. I haven't committed anything, and I didn't edit any file owned by another team.

## How it works
- **Writing files:** no file is changed in place any more. New contents go to a temporary file that is synced and then renamed. Short writes are continued, and every error is reported.
- **Migration:** the backup and `<name>.limits` are safely on the disk before one rename switches `<name>` to version 3. Version 1 goes straight to 3, which also fixes an overflow for large timeouts.
- **Save:** two files can't be renamed in one step, so a small journal (`<name>.journal.tmp`) records the old and new contents of both. If a save is interrupted, `open()` finishes it.
- **Rollback:** this is a rename, so it also works on a full disk.

## Tests
- `test_config_v3.cpp` covers the format, backup and rollback.
- `test_config_faults.cpp` puts an error or a power failure at every operation of one call, then at every operation of the next. It checks every disk state that `fs.hpp` allows afterwards, and it covers a full disk.
- `test_config_random.cpp` runs 1000 random sequences of calls and faults. I also ran 12,000 once.
- I broke the implementation in 13 ways to check the fault tests. They caught 12; the last one removed a sync that later syncs also cover.

The simulated disk is in `tests/faulty_fs.hpp`, which I added to the README, and shared test code is in `tests/machine.hpp`.

## Decisions the ticket doesn't settle
1. **Saving without loading:** `save()` returns `kIoError` and changes nothing if `<name>` exists but this store hasn't loaded it, for example after a rollback or a `kCorrupt`. If there is no file, it creates a new version 3 configuration.
2. **`open()` returning `kIoError`:** the settings are still loaded, so the machine can use them. A later `save()` or `open()` finishes the migration, including the backup.
3. **Cleanup failures:** if the new configuration is on the disk but removing temporary files fails, the call returns `kIoError`.
4. **Edits after an interrupted save:** if another program has since changed either file, the journal is ignored and the edit is kept.
5. **Duplicate keys:** if migrating would give the same key twice, such as `timeout` and `timeout_ms` in a version 1 file, `open()` returns `kCorrupt` and changes nothing.
6. **Versions above 1000000:** these are now `kCorrupt`, following `docs/format.md`; they used to be `kTooNew`.
7. **Misplaced limits:** a `limit.` line inside a version 3 `<name>` is kept, but `get()` ignores it because limits are only read from `<name>.limits`.

**Safety controller:** after a power failure during a save, it can briefly see the new limits next to the old `<name>`, until the next `open()`. Each file is complete, but it should not read them before `open()` if it needs them to match.