`ConfigStore` now upgrades to version 3 and addresses all three field reports. It builds, and the basic test and my new tests pass, both normally and with AddressSanitizer/UBSan. I haven't committed anything or edited any file owned by another team.

**Changes**
- **Safe writes:** every write goes to `<name>.tmp`, which is synced, renamed over the target, and followed by a directory sync. Short writes are continued and errors return `kIoError`. This covers the half-written file on a full disk and the empty file after a power failure.
- **Migration:** versions 1 and 2 go straight to version 3. The original is safely stored in `<name>.bak` before `<name>` is replaced.
- **Rollback:** `rollback()` renames `<name>.bak` over `<name>`, so it works even on a full disk.
- **Overflow:** the old code wrapped large timeouts when converting seconds to milliseconds. It now uses 64-bit arithmetic.

**Tests**
- `test_config_migration.cpp` covers the format rules, backup, rollback and temporary files.
- `test_config_power.cpp` injects power failures and errors into `open()`, `save()` and `rollback()`, using a new fake disk in `crash_fs.hpp`. It caught one bug in my first version: after a failed sync, `save()` could reuse the bad temporary file and report success for data that would be lost.
- The fake disk is my own reading of the comments in `fs.hpp`, not a test on the real machine.

**Decisions the ticket doesn't settle**
1. **Key clashes:** if migrating would create a duplicate key (say, a version 1 file with both `timeout` and `timeout_ms`), `open()` returns `kCorrupt` and changes nothing. Such a machine needs its file fixed by hand.
2. **Saving without a loaded file:** `save()` returns `kCorrupt` and writes nothing if `open()` hasn't succeeded, or if the settings wouldn't form a valid file. A failed `open()` or a `rollback()` clears the settings in memory.
3. **Version numbers above 1000000** are now `kCorrupt`, as `docs/format.md` says, not `kTooNew`.
4. **What rollback discards:** it restores the pre-upgrade file, so settings saved since the upgrade are lost. If the new software then runs `open()` again, it upgrades the file again.
5. **Temporary files** are left alone when `open()` returns `kNotFound`, `kCorrupt` or `kTooNew`.

**Limits**
- `Fs::list()` and `Fs::read()` can't say why they returned nothing. If both fail, an existing file is reported as `kNotFound`. An incomplete list could also leave a temporary file behind. The platform team would have to change `fs.hpp` to fix this.
- `set()` still doesn't check its input. A key containing `=`, or a value containing a newline followed by `x=y`, would be saved as something other than what you passed.