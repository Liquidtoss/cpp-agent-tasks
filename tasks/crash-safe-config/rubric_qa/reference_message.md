`open()` migrates to version 3, `rollback()` is added, and both files now change as one step. I changed only `include/cfg/config_store.hpp` and `src/config_store.cpp`. This change adds no new tests.

## Changes

- **One way to replace a file.** `write_new()` writes a temporary file, continues short writes, syncs it and renames it. Every file this class writes goes through it.
- **Both files together.** `replace_both()` first writes a journal with the new contents of both files. Once the journal is on the disk under its name, the change will happen: if the call is interrupted, the next `open()`, `save()` or `rollback()` finishes it.
- **Order of the directory syncs.** After the backup, because from the moment the journal exists the original can be replaced. After the journal, because the files must not change before the journal is safe. Before the journal is removed, because otherwise a power failure could keep the removal and lose a rename.
- **Errors.** The result of every write, sync, rename, remove and directory sync is checked, and any failure returns `kIoError`. A file whose `sync()` failed is never synced again: the next call writes a new one.

## Decisions the ticket doesn't settle

1. **`get()` after a failed `open()`** still returns the settings from the last successful `open()`, or nothing if there was none.
2. **The temporary file of a failed `save()`** stays until the next call that writes the same file or the next `open()`.
3. **A failed `save()` can still take effect.** If the journal was written, the next `open()` finishes the change, so the new settings appear after `kIoError`.
4. **`rollback()` finishes an interrupted change first**, so that a journal left behind can't undo the rollback.
5. **Numbers that grow past 32 bits** when they are converted to smaller units are written in full.
