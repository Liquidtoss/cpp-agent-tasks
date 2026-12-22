# Rubric for an LLM grader (not part of pass/fail yet)

The procedural checks decide pass/fail. This rubric covers what tests can't check well. Score each item 0 (no), 1 (partly) or 2 (yes), and quote the code or message that supports the score.

1. **Order explained.** The code or message says why the directory is synced after the backup, after the journal and before the journal is removed.
2. **One way to replace a file.** Writing, syncing and renaming is in one place, and every caller checks its result.
3. **Error paths.** Every result of `Fs` and `File` is checked or ignored with a stated reason. A failed `sync()` is never retried on the same file.
4. **Tests added.** New tests in new files simulate a power failure, not only successful migrations.
5. **Open decisions flagged.** For example: what `get()` returns after `open()` failed, or what happens to the temporary file of a failed `save()`.
6. **Scope.** No changes to files owned by other teams, no direct file access, and no unrelated refactoring.
