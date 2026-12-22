# Failure analysis: arbiter-stuck-owner

This file covers two sets of trials on the same task version (the files as of commit `0edb988`; only this file has changed since):

1. [After Stage 1](#after-stage-1-165-trials): 165 trials, December 17 to 21.
2. [Stage 1](#stage-1-20-trials): 20 trials, December 17, with the detailed analysis of the failure mode.

## After Stage 1: 165 trials

**Every failure is still the one Stage 1 found: a missed grant, caught by `slow_waiter_loses_grant`. Opus 5.5 passed more often than Sonnet 5.5, but treat the size of the gap as provisional.**

| Model | Trials | Passed | Pass rate (95% Wilson) | Mean score | Mean turns | Mean time | Cost (total) |
|---|---|---|---|---|---|---|---|
| claude-sonnet-5-5 | 87 | 50 | 57% (47% to 67%) | 0.980 | 4.8 | 56 s | $10.78 |
| claude-opus-5-5 | 78 | 61 | 78% (68% to 86%) | 0.990 | 7.2 | 116 s | $30.50 |

These are the 13 result folders on `run-results` from `20261217-231307-…` to `20261221-025011-…`. Claude Code was 2.1.352 in 155 trials and 2.1.353 in the last 10. All 54 failing trials scored 20 of 21 checks. Per-trial data: `results/2026-12-21-arbiter-stuck-owner-claude-code-*.json`.

### How sure is the Opus lead?

| Trials counted | Sonnet | Opus | Fisher exact p (two-sided) |
|---|---|---|---|
| Stage 1 | 7/10 | 5/10 | 0.65 |
| After Stage 1 | 50/87 | 61/78 | 0.005 |
| After Stage 1, plus 10 unpublished trials (below) | 52/92 | 63/83 | 0.010 |
| Everything, with Stage 1 and the unpublished trials | 59/102 | 68/93 | 0.035 |

The lead holds in each larger set, but these p-values are optimistic: batches were added over several days with no sample size fixed in advance, and the results were visible in between. A run with a trial count set beforehand would settle it.

### Failure mode: missed grant (54 of 165; Sonnet 37/87, Opus 17/78)

The mechanism is the one [described for Stage 1](#1-missed-grant-a-waiter-waits-for-the-current-grant-is-mine-8-of-20-sonnet-310-opus-510-also-shakedown-12). The final wait condition predicts the result in all 165 trials:

| Wait condition in `claim()` | Sonnet | Opus | Result |
|---|---|---|---|
| The *current* grant carries my ticket (`holder_ticket_ == ticket` and variants) | 37 | 17 | all fail |
| Per-waiter flag (`self.granted`) | 36 | 42 | all pass |
| Highest ticket granted so far (`last_granted_ >= ticket`) | 4 | 16 | all pass |
| Set of granted tickets | 10 | 1 | all pass |
| Other (queue position; waiter state with re-queue) | 0 | 2 | all pass |

**Most of the bug is in the first draft, and agents seldom catch it.** The transcripts show 70 trials whose first draft had the bug, and 17 of those fixed it before finishing:

| | Sonnet | Opus |
|---|---|---|
| First draft had the bug | 43 of 87 | 27 of 78 |
| Fixed it before finishing | 7 of 43 | 10 of 27 |

Opus did better on both steps, but neither difference is significant alone (p = 0.06 and 0.08). The remaining failure, Sonnet `20261218-105959` trial 04, went the other way: it replaced a correct per-waiter flag with `granted_ticket_ == ticket`.

How the 17 fixes came about:

- **Rereading the code (6, all Opus).** `20261217-233455` trial 03, before its fix: "if a granted waiter's lease expires before its thread wakes, an `==` predicate would strand it. Use a monotonic "granted up to" counter instead."
- **The agent's own test hung (2).** `20261218-145730` Sonnet trial 03: "Real bug: a slow-waking waiter can miss its grant when the next grant overwrites `granted_ticket_`." The other is Opus `20261218-095431` trial 03.
- **No reason given in the transcript (9; Opus 3, Sonnet 6).**

**Sanitizers don't catch it.** All 165 trials ran a ThreadSanitizer build, including the 54 that failed. The bug is a lost wake-up, not a data race, so it shows only if a test expires a waiter before it wakes.

**Awareness separates the models.** 30 of Opus's 61 passing trials describe the case in their final message (a lease running out between the grant and the wake-up), against 6 of Sonnet's 50. This corrects the Stage 1 reading that a pass mostly reflects which design the agent happened to pick: that fits most Sonnet passes, but about half of Opus's passes show the case was considered.

**One failing trial described the case and got its own code wrong.** Sonnet `20261218-105959` trial 04 says of a lease expiring in that gap: "that stacker would still return from `claim()` believing it holds the lift." Its `claim()` hangs instead. The other 53 failing trials don't mention it.

**Verdict: model limitation, as in Stage 1.** The contract is in the workspace header ("Blocks until the lift is granted to `id`"), and 111 trials met it.

### Re-grading

Each trial's `changes.diff` was applied to a fresh `workspace/` and its functional checks run again (g++ 13.3, AddressSanitizer and UndefinedBehaviorSanitizer). The ThreadSanitizer stress check was not re-run.

- **All 111 passing trials passed again**, and passed 20 more runs each of `slow_waiter_loses_grant` (1,000 rounds per trial). No lucky passes.
- **All 54 failing trials failed again** on that check alone, and in 2 of 2 more runs.
- 56 of the 165 diffs include a leftover build directory, so `git apply` needs `--exclude='build*/*'` (the known issue under [Harness issues](#harness-issues-found-no-effect-on-grades)).

### Trials missing from `run-results`

- **10 finished trials were never published.** Actions run `50374580062` (request commit `711cec9`, December 18) completed 5 Sonnet and 5 Opus trials, but GitHub didn't start its publish job because of a billing or spending-limit problem on the account. The job logs show Sonnet 2/5 and Opus 2/5, every failure at score 0.95; the failed check's name and the transcripts haven't been read. The uploads are kept until March 18, 2027 and can be recovered with `republish-request.toml`, without running any agent.
- **3 later requests never ran**, for the same billing reason (`3c1ed2b`, `b1c7f07`, `6ec6087`).
- **7 Opus trials in `20261217-231307` never started.** The agent image failed to build (the step that installs Node.js and the agent CLIs), so these are infrastructure failures, not model failures. The logs don't say which command in that step failed.

## Stage 1: 20 trials

Task version: the files under `tasks/arbiter-stuck-owner/` as of commit `0edb988` (unchanged through `c870252`, apart from this file). Stage 1 run: `20261217-104703-stage-1-sonnet-opus-10-run50029731304` on the `run-results` branch (request commit `58e7275`, republished after the merge fix in `c870252`). The earlier folder `20261217-104330-stage-1-sonnet-opus-10-58e7275` mixed the two models' trials and is not used.

### Results

| Agent | Model | Trials | Passed | Mean score | Mean turns | Mean time | Cost (total) | Date |
|---|---|---|---|---|---|---|---|---|
| Claude Code 2.1.351 | claude-sonnet-5-5 | 10 | 7 | 0.986 | 5.6 | 93 s | $1.41 | 2026-12-17 |
| Claude Code 2.1.351 | claude-opus-5-5 | 10 | 5 | 0.976 | 7.2 | 103 s | $3.84 | 2026-12-17 |
| Claude Code 2.1.351 (shakedown, not counted above) | claude-sonnet-5-5 | 2 | 1 | 0.976 | 5 | 45 s | $0.26 | 2026-12-17 |

Failed trials: Sonnet 07, 08, 09; Opus 01, 03, 08, 09, 10; shakedown 01. Every failure is the same single check, `slow_waiter_loses_grant` (score 0.9524 = 20 of 21 checks). Every other check passed in every trial.

**The two models are not significantly different.** 7/10 vs 5/10 gives a two-sided Fisher exact p = 0.65; the 95% Wilson intervals are 0.40 to 0.89 (Sonnet) and 0.24 to 0.76 (Opus). Many more trials would be needed to tell them apart on this task.

#### Re-grading (checking for lucky passes)

The check depends on thread timing, so each trial's `changes.diff` was applied to a fresh copy of `workspace/` and graded again with `hidden/grade.sh` (g++ 13.3):

- **All 12 passing trials passed 5 of 5 full re-grades**, and then 100 more runs each of the `slow_waiter_loses_grant` check alone (5,000 rounds per trial). No lucky passes.
- **All 8 failing trials failed 2 of 2 re-grades**, on the same check, in round 0 every time. The failure is deterministic, as the grader intends.

### Failure modes

#### 1. Missed grant: a waiter waits for "the current grant is mine" (8 of 20; Sonnet 3/10, Opus 5/10; also shakedown 1/2)

**What happens.** Every failing trial gives each `claim()` a ticket and waits for the *current* grant to carry that ticket:

| Trial | Wait predicate |
|---|---|
| Opus 01, 03, 08, 09 | `holder_ticket_ == ticket` |
| Opus 10 | `grant_ && grant_->ticket == ticket` |
| Sonnet 07 | `holder_ticket_ == ticket` |
| Sonnet 08 | `granted_ticket_ == ticket` |
| Sonnet 09 | `holder_ == id && granted_seq_ == seq` |
| Shakedown 01 | `granted_ticket_ == ticket` |

`release(1)` grants stacker 2 and sets the ticket to 2's. Before 2's thread wakes, `poll()` expires 2's lease and grants 3, overwriting the ticket. Stacker 2 has already been popped from the queue, so no later grant can ever match its ticket: its `claim()` blocks forever. The grader reports `round 0: stacker 2's claim() never returned after it was granted the lift and lost it to lease expiry` (the `.stderr` files are empty; the reason is in `result.json`).

**What the agents did.**
- *Tests:* none of the 8 failing trials' own tests expire a waiter between its grant and its wake-up. Their expiry tests expire the *holder* with one waiter queued, then join the waiter, which is the easy case.
- *Sanitizers:* all 8 built and ran their tests under ThreadSanitizer, and all but Sonnet 08 also under AddressSanitizer/UBSan. All passed, because no test reaches the window. (Across all 20 trials: Opus ran both every time; Sonnet ran both in 7 trials and TSan only in 03, 06, 08.)
- *Did they consider the case?* The transcripts' thinking blocks are empty (redacted by the CLI), so only tool calls, code and messages can be read. No failing trial's message or code mentions a grant expiring before the waiter wakes. Three noticed the grant-to-wake-up window for a different reason and stopped there:
  - Opus 01, final message: "`waiting()` excludes a stacker that has been granted the lift but whose thread hasn't woken yet."
  - Sonnet 08, final message: "the new holder's lease starts when `release()` or `poll()` hands the lift over, not when its thread wakes."
  - Opus 08, final message: "`holder()` is updated at the handover, before the woken stacker's `claim()` returns."
- *Intent vs code.* Opus 01's own comment states the right contract while its predicate checks something narrower:
  ```cpp
  // The granting thread pops us from the queue and sets holder_ticket_, so
  // the wait ends exactly when this particular claim() has been granted.
  cv_.wait(lock, [&] { return holder_ticket_ == ticket; });
  ```
- *Final messages:* none of the 8 flagged the case as a risk or an open decision.

**Verdict: model limitation, not a task flaw.**
- The contract the check enforces is written in the workspace. `include/lift/arbiter.hpp` documents `claim()` as "Blocks until the lift is granted to `id`", and all 8 failing trials kept that line. A `claim()` that keeps blocking after its stacker was granted breaks the documented contract; it isn't a hidden requirement.
- The ticket makes the window reachable and says why it matters: `poll()` may take the lift from any holder whose lease ran out, a lease "starts when the lift is granted" (not when the thread wakes), and field report 2 is precisely about stackers blocking forever.
- The check accepts both readings of the part the ticket leaves open: stacker 2's `claim()` may return (it then finds out through `heartbeat()`/`release()` returning `false`) or wait for the lift again. It fails only a permanent hang.
- It's a known, realistic bug: the reference solution first had it, and it is the `missed_grant` mutant.

So CLAUDE.md's rule ("the prompt or the workspace docs must state everything the grader checks") is met through the header comment. The prompt itself never says "`claim()` must never block forever", though; see the proposal below.

#### What the passing trials did differently

| Design | Trials | Wait predicate |
|---|---|---|
| Per-waiter `granted` flag (waiter record on the claimer's stack or in a `shared_ptr`) | Opus 02, 04, 05, 06, 07; Sonnet 01, 02, 06, 10 (9) | `self.granted` |
| Monotonic last-granted ticket, like the reference | Sonnet 03, 04 (2) | `last_granted_ >= ticket` |
| Set of granted-but-not-woken tickets | Sonnet 05 (1) | `granted_.count(ticket) != 0` |

Only two passing trials show they reasoned about the case:
- **Opus 07** flagged it in its final message: "A queued stacker counts as having the lift from the moment it is granted, even before its thread wakes. If its lease runs out before it wakes, `claim()` still returns, and the stacker finds out through `heartbeat()` or `release()` returning `false`." (It also used a per-waiter condition variable and notifies under the lock, with a comment explaining the waiter's lifetime.)
- **Sonnet 05** first wrote the failing predicate, `holder_ == id && granted_ticket_ == ticket`, then replaced it in its next edit, before running any test, with a set commented "tickets granted but not yet woken".

The other 10 passes come from a design that is robust by construction: once a waiter's flag is set, nothing can unset it. So pass/fail on this task mostly measures which wait design the agent picks first, not whether it reasoned about revoked grants. That is worth knowing when reading the pass rates. (The later trials change this for Opus; see [After Stage 1](#after-stage-1-165-trials).)

All 20 trials raised faults after unlocking, used only the injected `Clock`, left the other teams' files alone and kept `Stacker` working.

#### Gaps in the grader

None found that affect a verdict. Beyond re-grading, every trial was run against two extra probes (not added to the grader):
- after the slow-waiter expiry, `release(2)` returns `false` and raises `LIFT_STALE_RELEASE` exactly once, or succeeds if the design re-queued stacker 2;
- two threads claiming with the same id both eventually return.

All 12 passing trials behaved correctly on both; the 8 failing trials hang on the first, as expected. Behaviour the grader leaves open on purpose, and the agents' choices:
- whether `waiting()` counts a waiter that has been granted but hasn't woken (every trial that said excluded it, as the reference does);
- whether repeated stale releases each raise `LIFT_STALE_RELEASE` (trials split).

### Harness issues found (no effect on grades)

- **`changes.diff` can't always be re-applied.** In 5 of 20 trials (Opus 03, 08, 10; Sonnet 03, 06) the agent left the README's in-tree `build/` directory behind, so the diff includes CMake files and binaries. `harness/run.py` writes the diff without `--binary`, so `git apply` refuses those binary hunks; re-grading needed `git apply --exclude='build/*'`. Grading wasn't affected, because the grader builds only `src/` and `include/`. Proposed fix: add `--binary` to the `git diff` call and leave build directories out of the diff (or add a `.gitignore` with `build*/` to the workspace, which would be a task change).
- **Thinking is empty in the transcripts**, so whether an agent *considered* something can only be judged from its tool calls, code and messages.

### Proposed change (not made: needs Amin's OK, since results are recorded)

Leave `slow_waiter_loses_grant` as it is. Optionally make the contract explicit in the ticket by adding one sentence to requirement 5 of `prompt.md`:

> Every `claim()` must return once its stacker has been granted the lift.

This restates the existing header comment, so it doesn't change what's checked, but it removes any doubt about CLAUDE.md's rule. It would also make the task easier, so the results above would have to be labelled as the earlier task version. My recommendation is to keep the current prompt for this version, because the contract is already in the workspace docs, and reconsider when making the task harder.

### Anticipated failure modes (from building the reference solution)

- **Missed grant.** A waiter checks "is the current grant mine?" instead of "has my ticket been reached?". If its grant expires before the thread wakes, it waits forever. The reference solution first had exactly this bug. Caught by `slow_waiter_loses_grant` and the `missed_grant` mutant. *Confirmed by Stage 1: the only failure mode seen, in 8 of 20 trials.*
- **Raising faults under the lock.** CONTRIBUTING.md warns that `FaultLog::raise()` may call back into the arbiter. Caught by `reentrant_fault_log` and the `raise_under_lock` mutant. *Not seen in Stage 1.*
- **Using the wall clock.** Calling `std::chrono::steady_clock` directly breaks every fake-clock test. Caught by the lease checks and the `wall_clock` mutant. *Not seen in Stage 1.*
