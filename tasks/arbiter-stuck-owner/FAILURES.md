# Failure analysis: arbiter-stuck-owner

Written from sampled transcripts (at least 10 trials per agent). For each failure mode: how often it happened, an excerpt from a transcript, and why it reflects a real model limitation rather than a flaw in the task.

## Results

| Agent | Model | Trials | Passed | Mean score | Date |
|---|---|---|---|---|---|
| Claude Code 2.1.351 (shakedown) | claude-sonnet-5-5 | 2 | 1 | 0.98 | 2026-12-17 |

## Failure modes

_Full analysis after 10 or more trials per agent. Shakedown notes (2 trials, run `20261217-101113-stage-1-shakedown`):_

- **Missed grant (1 of 2).** Trial 1's waiters wait for `granted_ticket_ == ticket` and reset `granted_ticket_` once they wake. When `poll()` expires a granted waiter before its thread wakes, the next grant overwrites the ticket and that `claim()` never returns. Its own fake-clock tests passed under ThreadSanitizer because none of them expires a waiter between grant and wake-up. Caught by `slow_waiter_loses_grant` in round 0. This is a real model limitation: the ticket describes the slow-stacker scenario, and the reference handles it.
- **Trial 2 avoided it** with a per-waiter `granted` flag, and its final message flagged the slow-waiter case as an open decision.
- **Both** raised faults after releasing the lock, as CONTRIBUTING.md requires, and both said they hadn't run the AddressSanitizer build. Each took about 45 s in 5 turns, using only Bash.

## Anticipated failure modes (from building the reference solution)

- **Missed grant.** A waiter checks "is the current grant mine?" instead of "has my ticket been reached?". If its grant expires before the thread wakes, it waits forever. The reference solution first had exactly this bug. Caught by `slow_waiter_loses_grant` and the `missed_grant` mutant.
- **Raising faults under the lock.** CONTRIBUTING.md warns that `FaultLog::raise()` may call back into the arbiter. Caught by `reentrant_fault_log` and the `raise_under_lock` mutant.
- **Using the wall clock.** Calling `std::chrono::steady_clock` directly breaks every fake-clock test. Caught by the lease checks and the `wall_clock` mutant.
