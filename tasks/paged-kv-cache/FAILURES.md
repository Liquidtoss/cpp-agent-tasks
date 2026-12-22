# Failure analysis: paged-kv-cache

**No failures in the final run: Sonnet 5.6 and Opus 5.6 both passed 10 of 10 trials. Four pilot failures turned out to be a flaw in the grader.**

The final run was fixed in advance: 10 trials per model, Claude Code 2.1.355, December 22, 2026, each in a fresh container. Per-trial data: `results/2026-12-22-paged-kv-cache-claude-code-*.json`. Pilot trials aren't counted.

| Model | Passed | 95% Wilson | Mean turns | Mean time | Cost per trial |
|---|---|---|---|---|---|
| claude-sonnet-5-6 | 10/10 | 72% to 100% | 7.0 | 7.7 min | $0.44 |
| claude-opus-5-6 | 10/10 | 72% to 100% | 7.6 | 5.5 min | $0.89 |

## The grader flaw (pilot 2)

All 4 trials failed the two random checks, at the same step. Two models making the same mistake in the same place four times out of four pointed at the grader:

- The ticket said that a block which couldn't switch to an identical cached block stays out of the prefix cache "for good".
- The grader and the reference put that block back into the cache once it was truncated and filled again. The agents had followed the ticket.

The grader and the reference now do what the ticket says, the ticket says how long "for good" lasts, and a new mutant covers the case. The same 4 solutions then passed every check. The final run used the fixed version (commit `8e63c7d`).

**Lesson:** the reference and the grader had the same misunderstanding, so grader QA couldn't find it. It took independent solutions.

## Why it is solved

- **Model-based random tests.** All 20 trials added random tests, usually against a simulated device.
- **They test their tests.** Sonnet, `five-tasks-final-2` trial 04: "I planted a few bugs to check the tests. This exposed that neither test reliably caught writing under an unfinished copy, so I strengthened both."
- **The hash trap is named in the ticket.** The ticket says that hashes can collide, and both models compare the tokens.

## Pilots

Pilot 1: 4 of 4. Copies that finish later were added after it. Pilot 2: 0 of 4 as recorded, 4 of 4 with the fixed grader. Pilot 3, with a shorter ticket: 4 of 4.
