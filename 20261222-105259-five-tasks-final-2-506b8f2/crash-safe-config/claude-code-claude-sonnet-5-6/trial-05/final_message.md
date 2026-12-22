Version 3 with migration, backup, `rollback()` and power-safe saving is in place. The code builds, and the existing test and the new `tests/test_config_v3.cpp` pass, both normally and with AddressSanitizer and UndefinedBehaviorSanitizer.

**The three field reports**
- **Empty file after a power failure:** no file is written in place any more. Each one goes to a temporary file, is synced, then renamed over the old one.
- **Original gone:** migration saves `<name>.bak` before it touches `<name>`, and `rollback()` restores it.
- **Full disk reported as success:** every write, sync and rename result is now checked, and short writes are continued.

**Keeping the two files together**
- **Migration and rollback** switch over with a single rename of `<name>`, because versions 1 and 2 ignore `<name>.limits`.
- **A `save()` that changes both files** first records both new contents in `<name>.journal.tmp`. If it's interrupted after that, the next `open()` finishes it.
- **One limit on this:** until that `open()`, the safety controller or other readers can see one new file and one old one. Each is complete, which the ticket allows, but they may not match.

**Tests**
`tests/fault_fs.hpp` is a new fake disk that fails single operations or cuts the power. The new test does this at each step of migration, rollback and saving, including some follow-up calls after a failure. It's a model of the guarantees in `fs.hpp`, not a test on the machine's real disk. I also added one line about it to `README.md`.

**Decisions the ticket doesn't settle**
- **Invalid `set()` input:** it is ignored if the file format can't hold it (newlines, `=` in a key, an empty or `#` key), or if the key is `version`. Before, it could corrupt the file.
- **`save()` with nothing loaded:** it returns `kNotFound` instead of writing an empty file. This includes after a failed `open()` or a `rollback()`.
- **Clashing names during migration:** if a setting must be renamed but the new name already exists (say `speed` and `speed_um_s`), `open()` returns `kCorrupt` and changes nothing. That machine needs a manual fix.
- **Converted numbers:** they are rewritten in plain form, without leading zeros. A version 2 `timeout_ms` line is checked but left byte for byte.
- **Misplaced settings:** a `limit.*` line that another program put in `<name>`, or the reverse, stays where it is and still works with `get()` and `set()`.
- **Interrupted `rollback()`:** `open()` doesn't finish it. If the original was already back, `open()` migrates it again; call `rollback()` again first to stay on the old version.
- **Old journal:** if `<name>` is version 1 or 2, any leftover save journal is discarded rather than applied over it.

**One risk to check**
`rollback()` trusts whatever is in `<name>.bak`. Suppose someone put an old-version file back by hand, leaving an earlier backup, and the next upgrade failed before replacing that backup. `rollback()` would then restore the older configuration over the current one. I followed the ticket's wording; if you'd rather guard against this, we need to decide what `rollback()` should return then.