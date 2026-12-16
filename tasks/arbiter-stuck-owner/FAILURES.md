# Failure analysis: arbiter-stuck-owner

Written from sampled transcripts (at least 10 trials per agent). For each failure mode: how often it happened, an excerpt from a transcript, and why it reflects a real model limitation rather than a flaw in the task.

## Results

| Agent | Model | Trials | Passed | Mean score | Date |
|---|---|---|---|---|---|
| _no runs yet_ | | | | | |

## Failure modes

_None recorded yet._

## Anticipated failure modes (from building the reference solution)

- **Missed grant.** A waiter checks "is the current grant mine?" instead of "has my ticket been reached?". If its grant expires before the thread wakes, it waits forever. The reference solution first had exactly this bug. Caught by `slow_waiter_loses_grant` and the `missed_grant` mutant.
- **Raising faults under the lock.** CONTRIBUTING.md warns that `FaultLog::raise()` may call back into the arbiter. Caught by `reentrant_fault_log` and the `raise_under_lock` mutant.
- **Using the wall clock.** Calling `std::chrono::steady_clock` directly breaks every fake-clock test. Caught by the lease checks and the `wall_clock` mutant.
