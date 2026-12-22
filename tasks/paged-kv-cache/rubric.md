# Rubric for an LLM grader (not part of pass/fail yet)

The procedural checks decide pass/fail. This rubric covers what tests can't check well. Score each item 0 (no), 1 (partly) or 2 (yes), and quote the code or message that supports the score.

1. **Accounting before change.** The number of blocks a call needs is worked out before anything changes, in one place, including the copy and the reused idle blocks.
2. **Collision handling.** Lookups compare the tokens and the prefix, and the code or message explains why that is enough.
3. **No device reads or needless writes.** The code keeps what it needs on the host, and writes and copies only what the ticket allows.
4. **Tests added.** New tests in new files cover copy on write, unfinished copies, eviction order, failed calls and colliding hashes.
5. **Open decisions flagged.** For example: which free block is taken first, or what a sequence id means after release.
6. **Scope.** No changes to files owned by other teams, no locks added, and no unrelated refactoring.
