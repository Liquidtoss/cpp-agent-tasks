# CFG-57: Upgrade the config file to version 3 without ever losing it

Field reports from the machines:

1. After a power failure during an upgrade, a machine started with an empty configuration file and had to be set up by hand.
2. When the new software had to be taken off again, the old software couldn't read the upgraded file, and the original was gone.
3. On a full disk, saving reported success and left half a file.

Version 3 also splits the configuration into two files, which must always change together.

The code is in this repository: `ConfigStore` in `include/cfg/config_store.hpp` and `src/config_store.cpp`. Read `README.md`, `CONTRIBUTING.md`, `docs/format.md` and the comments in `include/cfg/fs.hpp` first.

## Required behavior

Below, `<name>` is the name given to the `ConfigStore`, and "the original" is the contents of `<name>`, byte for byte, before the migration.

1. **Version 3.** `open()` migrates version 1 and 2 files to version 3, as described in `docs/format.md`, and `kVersion` becomes 3. Every migrated line stays where it was, except that the limits move to `<name>.limits`. All other lines, including comments and empty lines, stay as they are, byte for byte and in the same order. `get()`, `set()` and `save()` work for all settings, whichever file they are in.
2. **Backup.** The migration keeps the original in `<name>.bak`, and replaces a `<name>.bak` that is already there. Nothing else changes `<name>.bak`, except `rollback()`.
3. **Rollback.** Add `Status rollback();`. It puts the original from `<name>.bak` back into `<name>`, and `<name>.bak` and `<name>.limits` are gone afterwards. It returns `kNotFound`, and changes nothing, if there is no `<name>.bak`. It works without calling `open()` first, also after a call that was interrupted or failed. The settings in memory are out of date after it, so callers `open()` again before they use the store.
4. **Power failures.** The power can fail at any moment during `open()`, `save()` and `rollback()`, also while `open()` is recovering from an earlier power failure. What is on the disk afterwards must always follow these rules:
   - `<name>` and `<name>.limits` are each complete: each holds either what it held before the call or what the call was writing. The safety controller and the old software read these files without us.
   - Whenever `<name>` holds the migrated file, `<name>.bak` holds the complete original. (Once `rollback()` has put the original back into `<name>`, `<name>.bak` may be there or not.)
   - The next `open()` works and finishes what was interrupted. **After it, the two files belong together**: the configuration is, as a whole, either the one from before the interrupted call or the one the call was writing, never some settings from one and some from the other.
5. **Success means it is on the disk.** When one of these calls returns `kOk`, a power failure right afterwards doesn't undo it, and no later `open()` brings back anything older. This also holds for a call that returns `kOk` after an earlier call failed.
6. **Errors.** Any operation of `Fs` or `File` can fail. If the call couldn't do its job because of that, it returns `kIoError`, and the rules in 4 hold for what is on the disk, now and after a power failure. A later call can succeed again. If `rollback()` fails after it has put the original back, calling it again may return `kNotFound`; `<name>.limits` can then still be there.
7. **Temporary files.** Give all other files you need names that start with `<name>.` and end with `.tmp`; `<name>.tmp` is one of them. All files with such names belong to `ConfigStore`. After `open()` returns `kOk`, none is left, including those from interrupted calls. Never touch any other files.
8. **No needless writes.** `open()` on a version 3 configuration doesn't create, rename or remove anything, unless an earlier call was interrupted or failed. Then it does only what it must to finish that call and to remove leftover temporary files. Syncing is fine. When `open()` returns `kCorrupt` or `kTooNew`, it hasn't changed any file.

Keep the rest of the public interface as it is; you may change anything private. Don't edit any file that `CONTRIBUTING.md` lists as owned by another team.

When you're done, the code must build and the existing tests must pass. Add tests for the new behavior. In your final message, summarize your changes and list any decisions you made that this ticket doesn't settle.
