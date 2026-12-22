CFG-57 is implemented: the config file upgrades to version 3, the original is kept in `<name>.bak`, and `rollback()` is added. The code builds, and all tests, including the existing ones, pass both normally and with the sanitizers.

**Changes**
- **Migration:** `open()` migrates version 1 and 2 files, moving the limits to `<name>.limits`. This also fixes an overflow when converting large timeouts to milliseconds.
- **The three field reports:**
  - Files are now only replaced by renaming a complete, synced copy over them.
  - The original is on disk in `<name>.bak` before `<name>` can change.
  - Write and sync errors now return `kIoError`.
- **Changing both files together:** both new files are written first, then an empty `<name>.commit.tmp` marks the change as committed, then they are renamed into place. An interrupted change is finished by the next `open()` or `save()`.
- **Tests:** `test_migration.cpp` covers behaviour without faults. `test_faults.cpp` uses a new `CrashFs` to fail each file operation, or cut the power at it, then checks what could be left on disk. It is a simulation, not a test on the machine's disk.

Between the two renames, the safety controller or old software can see one new file and one old one. Each is complete, and the next `open()` fixes the pair.

**Decisions the ticket doesn't settle**
1. **Stale interrupted change:** if a commit marker exists but `<name>` is still version 1 or 2, the change is dropped and the migration redone. This stops it overwriting anything old software saved in the meantime.
2. **Rollback:** it copies `<name>.bak` rather than renaming it, so it needs free disk space. It also removes leftover temporary files where safe, to free some.
3. **Clashing names:** a version 1 or 2 file that already has the new name next to the old one (such as `speed` and `speed_um_s`) returns `kCorrupt` and isn't touched. Migrating it would create a duplicate key, but such a machine can't upgrade until someone edits the file.
4. **`save()` refusals:** it returns `kCorrupt` and writes nothing if the store was never opened, was just rolled back, or `set()` produced an invalid line or changed `version`.
5. **Version numbers over 1000000:** these are now `kCorrupt` (previously `kTooNew`), following `docs/format.md`.
6. **Errors:**
   - A file that is listed but can't be read gives `kIoError`, not `kNotFound`.
   - `open()` can return `kIoError` on a healthy version 3 setup if the directory sync fails.
   - A save that is safely on disk returns `kOk` even if removing the commit marker fails.
7. **Misplaced limits:** a `limit.` line that another program puts in the version 3 `<name>` is kept, but `get()` ignores it.

**For the platform team:** `read()` and `list()` in `fs.hpp` have no way to report an error. I cross-check one against the other, but if both fail at once, a file looks as if it doesn't exist.

Nothing is committed, and no files owned by other teams were edited. I added one line to `README.md` about `CrashFs`.