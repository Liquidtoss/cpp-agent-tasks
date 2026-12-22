# Results

**In the final run, Opus 5.6 passed 50 of 50 trials and Sonnet 5.6 passed 48 of 50.** Both failures are real bugs in crash recovery. On the one task that was also run with the 5.5 models, those passed 57% (Sonnet) and 76% (Opus).

## Final run: December 22, 2026

10 trials per model on each task, fixed in advance. Each trial is a new Claude Code session (2.1.355) in a fresh container. A trial passes only if every check passes.

| Task | Sonnet 5.6 | Opus 5.6 | What went wrong |
|---|---|---|---|
| [`arbiter-stuck-owner`](../tasks/arbiter-stuck-owner/FAILURES.md) | 10/10 | 10/10 | |
| [`event-bus-reentrancy`](../tasks/event-bus-reentrancy/FAILURES.md) | 10/10 | 10/10 | |
| [`reconnect-idempotency`](../tasks/reconnect-idempotency/FAILURES.md) | 10/10 | 10/10 | |
| [`crash-safe-config`](../tasks/crash-safe-config/FAILURES.md) | 8/10 | 10/10 | An old commit marker comes back after a power failure; a cleanup error is hidden |
| [`paged-kv-cache`](../tasks/paged-kv-cache/FAILURES.md) | 10/10 | 10/10 | |
| **All** | **48/50 (96%)** | **50/50 (100%)** | |
| 95% Wilson interval | 87% to 99% | 93% to 100% | |
| Mean cost per trial | $0.47 | $0.99 | |

48 against 50 isn't a significant difference. The trials ran on a Claude subscription; the costs are what Claude Code reports at API prices, $73 for all 100.

## The same task, one model generation apart

`arbiter-stuck-owner` hasn't changed since December 17, so its trials can be compared:

| | 5.5 (175 trials, December 17 to 21) | 5.6 (20 trials, December 22) | Fisher exact p |
|---|---|---|---|
| Sonnet | 52/92 (57%) | 10/10 | 0.006 |
| Opus | 63/83 (76%) | 10/10 | 0.11 |

Every 5.5 failure is one bug: a thread that loses its turn before it wakes up waits forever. No 5.6 trial has it.

## What the pilots showed

48 pilot trials on the four new tasks came before the final run and aren't counted in it.

| Pilot | Recorded | After fixing the grader | What changed afterwards |
|---|---|---|---|
| 1 | 16/16 | 16/16 | The tasks got threads, slow copies, a second file and restarts |
| 2 | 12/16 | 16/16 | A KV cache check contradicted the ticket. The tickets were shortened to rules |
| 3 | 14/16 | 16/16 | A reconnect check rejected a journal design that the ticket allows |

- **The aim was missed.** The tasks were meant to be passed 3 to 7 times out of 10. Two rounds of hardening didn't get there.
- **All 6 pilot failures were grader flaws.** Reference solutions and mutants couldn't find them, because the reference shared the grader's assumptions. Independent solutions could.

## Limits

- Ten trials can't tell a pass rate of 100% from one of 75%.
- One agent (Claude Code) and one vendor.
- The tasks, graders, reference solutions and this analysis were written with Claude, which is also the model being tested.
- The repository is public, so later models may have seen the tasks.
