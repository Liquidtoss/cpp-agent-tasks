# Failure analysis: crash-safe-config

**Sonnet 5.6 passed 8 of 10 trials and Opus 5.6 passed 10 of 10. Both failures are real bugs in the same place: cleaning up the commit marker after the change itself has succeeded.** This is the only task in the final run on which a trial failed.

The final run was fixed in advance: 10 trials per model, Claude Code 2.1.355, December 22, 2026, each in a fresh container. Per-trial data: `results/2026-12-22-crash-safe-config-claude-code-*.json`. Pilot trials aren't counted.

| Model | Passed | 95% Wilson | Mean turns | Mean time | Cost per trial |
|---|---|---|---|---|---|
| claude-sonnet-5-6 | 8/10 | 49% to 94% | 8.7 | 9.0 min | $0.62 |
| claude-opus-5-6 | 10/10 | 72% to 100% | 8.2 | 9.8 min | $1.35 |

8/10 against 10/10 isn't a significant difference (two-sided Fisher exact p = 0.47).

Both failing solutions use the same sound idea as the reference: get both new files onto the disk, write a marker that commits the change, put the files in place, and remove the marker. Both trials fail again on every re-grade.

## 1. A marker that comes back (Sonnet, `five-tasks-final-2` trial 01)

**Check:** `errors_during_save`: "save() when "sync_dir" fails, then a power failure while calling it again, the next open(): expected kOk, got kCorrupt".

**What happens:**

1. `save()` puts both files in place and removes the marker. The `sync_dir()` after that fails. `save()` ignores this and returns `kOk`, because the settings are safe. The marker's removal isn't on the disk yet.
2. The next `save()` starts with `recover()`, which begins like this:
   ```cpp
   if (temporary_files().empty()) return true;
   // What an earlier call did may not be on the disk yet. Don't build on it before it is.
   if (!fs_.sync_dir()) return false;
   ```
   The marker is gone from the directory listing, so `recover()` returns before the sync that its own comment asks for.
3. `save()` creates new temporary files under the same names, and the power fails.
4. After the restart, the old marker is back, next to a half-written new limits file. `open()` takes that for a committed change, installs the half-written file, and returns `kCorrupt`. The machine has lost its safety limits.

Returning `fs_.sync_dir()` instead of `true` in that one line makes all 23 hidden scenario checks pass.

**Why its own tests missed it.** The agent wrote a good disk simulator, and tested a power failure at every operation, an error at every operation, and an error followed by a complete second call and then a power failure. It never cut the power *during* the second call. The final message shows the assumption: "if the new settings are safely on disk and only removing the marker fails, it returns `kOk`. The next call cleans up."

**Verdict: model limitation.** `fs.hpp` says that of the directory changes after the last successful sync, "any combination can have reached the disk". The ticket says that any operation can fail and that the power can fail at any moment.

## 2. A cleanup error that `open()` hides (Sonnet, `five-tasks-final-4` trial 02)

**Check:** `errors_during_open`: "open() when "remove press.cfg.commit.tmp" fails but the call returned kOk: the temporary file press.cfg.commit.tmp is left".

**What happens.** `save()` and the migration in `open()` share one function, which ends like this:

```cpp
// The change is on the disk. If this fails, a later recover() removes the
// commit file.
if (fs_.remove(commit_name_)) fs_.sync_dir();
return true;
```

That is fine for `save()`. But requirement 7 says about temporary files that "after `open()` returns `kOk`, none is left", so `open()` has to report the error. The final message describes the choice for `save()` only: "A save that is safely on disk returns `kOk` even if removing the commit marker fails."

**Verdict: model limitation, a mild one.** No settings are lost. The agent reused a helper whose promise is weaker than what one of its callers must guarantee.

## What the passing trials did differently

- **Opus checked its tests by breaking its code.** 7 of 10 Opus final messages say that it removed safety steps one at a time to see whether its tests noticed, for example "I removed 13 safety steps from the code one at a time, and the tests caught 12." 1 of 10 Sonnet messages says something similar. With 10 trials, this is an observation and not a proven cause.
- **Fault simulators find real bugs.** Three Sonnet trials, including the first failing one, and one Opus trial report that their simulator caught a bug in their first version.

## Pilots

All 12 pilot trials passed, in three pilots of 4. After pilot 1 the task got the second file that must change together with the first. After pilot 2 the ticket was shortened to state rules without listing the cases that are easy to miss. Both failures came after that. The ticket used in the final run hasn't changed since commit `8e63c7d`.
