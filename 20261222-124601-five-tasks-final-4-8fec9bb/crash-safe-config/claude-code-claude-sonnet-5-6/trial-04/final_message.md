`open()` now migrates version 1 and 2 files to version 3, and `rollback()` is added. The build succeeds and all tests pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer. I haven't committed anything, and I didn't touch the other teams' files.

**The three field reports**
- **Empty file after a power failure:** no file is written in place any more. New contents go to a temporary file, which is synced and then renamed over the old one.
- **No way back:** the migration saves the original to `<name>.bak` before changing anything, and `rollback()` restores it.
- **Full disk reported as success:** write, sync, rename and directory sync errors are now checked and return `kIoError`.

**Other changes**
- **Two files changing together:** both new contents are first saved in `<name>.journal.tmp`. If a call is interrupted, the next `open()` finishes it.
- **Overflow fix:** the old code overflowed when converting large version 1 timeouts to milliseconds.
- **Tests:** `test_migration.cpp` covers the normal behaviour. `test_faults.cpp` cuts the power and injects failures at each file operation, using a simulated disk in `sim_fs.hpp`. I broke the code three ways on purpose, and it caught each one.

**One thing to check with the safety controller's owners:** after a power cut during an upgrade or save, `<name>` and `<name>.limits` are each complete but may not match until the next `open()`. During an upgrade, the limits file may not exist yet. Two separate files can't be replaced in one step.

**Decisions the ticket doesn't settle**
- **Edits by other software:** if `<name>` has changed since an interrupted call, the journal is dropped rather than overwriting that edit.
- **Nothing loaded:** `save()` returns `kNotFound` before `open()`, after a failed `open()` and after `rollback()`. Before, it could write an empty file. A failed `open()` also clears the settings in memory.
- **Invalid `set()`:** it silently ignores anything that would corrupt the file (newlines, `=` in a key, an empty or `#` key), the key `version`, and calls made before `open()`.
- **Rollback:** it restores the original exactly, so changes saved since the upgrade are lost. It doesn't check the backup's contents first.
- **Misplaced settings:** a `limit.` line that another program put in `<name>` (or the reverse) stays there, and `get()` and `set()` still find it.
- **Version numbers:** above 1000000 is now `kCorrupt` rather than `kTooNew`, following the format document.
- **Strictness:** `open()` returns `kIoError` if the directory sync or temporary-file cleanup fails, even when the files themselves read fine.

**Limits that remain**
- **Undetectable read errors:** `Fs::list()` can't report failure. If `read()` and `list()` both fail while directory sync still works, an existing file looks missing. The platform team could fix this in `fs.hpp`.
- **Duplicate keys:** if an old file already contains `speed_um_s` alongside its own speed setting, the migration produces that key twice.