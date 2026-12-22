`ConfigStore` now upgrades to version 3 with a backup, has `rollback()`, and survives power failures and disk errors at any point. The code builds, and all tests pass, also with the address and undefined-behavior sanitizers. I haven't committed anything.

## What changed
- **All writes:** new contents go to a temporary file that is synced and then renamed, so no live file is ever written in place. Errors and partial writes are now noticed and reported.
- **Upgrade:** it writes `<name>.bak`, then `<name>.limits`, then `<name>`. The last rename is what makes the upgrade happen.
- **`save()`:** both new files are fully on the disk before a small marker file (`<name>.commit.tmp`) commits the save. If the save is interrupted after that, the next `open()` only has to rename files, which needs no disk space.
- **`rollback()`:** it renames the backup into place, so it also works on a full disk. It cancels any unfinished save too.
- **Older bugs fixed:** large version 1 timeouts overflowed when converted to milliseconds, and version numbers above 1000000 were reported as too new instead of corrupt.
- **README:** it now lists the files on the machine.

## Tests
- `test_config_v3.cpp` covers normal behavior.
- `test_config_faults.cpp` cuts the power or injects errors at every file operation of upgrade, save and rollback, and again in the call that follows.
- I removed 17 safeguards one at a time, and the tests caught 15. The other two are extra directory syncs that my simulated disk can't show a need for. I kept them as a precaution.

## Decisions the ticket doesn't settle
1. **Old `.bak` file:** `rollback()` always restores whatever is in `<name>.bak`. If an unrelated old backup was already there and the upgrade stopped before replacing it, `rollback()` puts that old backup into `<name>`, and the current file is lost.
2. **Interrupted `rollback()`:** if it stops after the original is back, `<name>.limits` can remain and calling it again returns `kNotFound`. The ticket allows this for failures; I treat power cuts the same way.
3. **Name clash:** if the old file already uses a new key next to the old one (such as `timeout` and `timeout_ms` in version 1), `open()` returns `kCorrupt` and changes nothing.
4. **`save()` without a successful `open()`:** it can only create a new configuration. If `<name>` exists, it returns `kIoError`.
5. **Unstorable settings:** `save()` returns `kCorrupt` and writes nothing for a value with a newline, for example. `set("version", …)` is ignored.
6. **Settings in the wrong file:** a `limit.` setting in `<name>`, or another setting in `<name>.limits`, is still found and changed where it is, but not moved.
7. **Unreadable files:** a file that is listed but can't be read gives `kIoError`, not `kNotFound` or `kCorrupt`.