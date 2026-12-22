`ConfigStore` now migrates to version 3, keeps a backup, has `rollback()`, and addresses all three field reports. The code builds without warnings, and the existing and new tests pass, also with the sanitizers.

**What changed** (`include/cfg/config_store.hpp`, `src/config_store.cpp`)
- **Empty file after a power failure:** no file is overwritten in place any more. Each one is written to a temporary file, synced, then renamed over the old one.
- **Two files changing together:** both new files are written first, then committed with a journal (`<name>.journal.tmp`). The next `open()` or `save()` finishes an interrupted change. A full disk makes the call fail before either file changes.
- **Going back to the old software:** the migration saves `<name>.bak` first. `rollback()` renames it back over `<name>`, so it needs no free space.
- **False success on a full disk:** every write, sync and rename is now checked.
- **Overflow:** converting a large version 1 `timeout` to milliseconds used to wrap around silently. It no longer does.

**Tests**
- `tests/test_migration.cpp` covers the format, backup, rollback and refused files.
- `tests/test_faults.cpp` uses a new fake disk (`tests/fault_fs.hpp`) to fail operations and cut the power at each step of migration, save and rollback, including follow-up calls.
- This tests my reading of the guarantees in `fs.hpp`, not a real machine's disk.

**Decisions the ticket doesn't settle**
1. **A `kIoError` save can still take effect.** If it failed after the journal was committed, the next `open()` or `save()` completes it.
2. **Name clashes:** a file with both `speed` and `speed_um_s` (or, in version 1, both `timeout` and `timeout_ms`) is `kCorrupt` and left unchanged. Migrating it would duplicate a key or drop a line. Such a machine won't start on the new software until someone fixes the file.
3. **Outside edits:** if someone else changes either file after an interrupted save, the rest of that save is dropped rather than overwriting their edit. This can leave one file new and the other old.
4. **Interrupted rollback:** if the original is already back, the next `open()` simply migrates it again.
5. **`save()` refusals:** with nothing loaded (including after `rollback()`), it returns `kIoError`. If a setting would break the file format, such as a value with a newline, it returns `kCorrupt` and writes nothing.
6. **`set("version", …)`** is ignored.
7. **Limits:** in version 3, `limit.*` settings are read only from `<name>.limits`.
8. **Version numbers above 1000000** are now `kCorrupt`, as `docs/format.md` says, not `kTooNew`.
9. **Cleanup failures:** if removing temporary files fails, the call returns `kIoError` even though the new settings may already be saved.

**Question for the platform team:** `fs.hpp` doesn't say how `read()` and `list()` report errors. I assumed a failed `read()` returns empty and a failed `list()` returns a list without `<name>`, and I check each against the other. A `list()` that fails by returning only some of the files could go unnoticed.