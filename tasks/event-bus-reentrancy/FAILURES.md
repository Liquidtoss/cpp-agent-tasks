# Failure analysis: event-bus-reentrancy

**No failures: Sonnet 5.6 and Opus 5.6 both passed 10 of 10 trials. The task is solved by current models and doesn't separate them.**

The final run was fixed in advance: 10 trials per model, Claude Code 2.1.355, December 22, 2026, each in a fresh container. Per-trial data: `results/2026-12-22-event-bus-reentrancy-claude-code-*.json`. Pilot trials aren't counted.

| Model | Passed | 95% Wilson | Mean turns | Mean time | Cost per trial |
|---|---|---|---|---|---|
| claude-sonnet-5-6 | 10/10 | 72% to 100% | 5.8 | 6.5 min | $0.51 |
| claude-opus-5-6 | 10/10 | 72% to 100% | 7.6 | 6.1 min | $1.17 |

## Why it is solved

- **The main trap is well known.** The solutions read here keep the bus's state in a shared block that outlives the bus, and never hold the lock while a handler runs. Opus, `five-tasks-final-4` trial 03: "One mutex protects that data, and it is never held while a handler or a captured object's destructor runs."
- **The agents test what the grader tests.** All 20 trials used the sanitizer builds.
- **They see past the ticket.** Sonnet, `five-tasks-final-2` trial 01, noticed that two rules pull in different directions when a handler destroys the bus while another thread runs a handler, and chose the safe one: "returning early would let you delete objects still in use (rule 2)." The same trial warns that `AlarmPanel`, which another team owns, isn't thread-safe.

## Pilots

All 12 pilot trials passed. The first version had one thread. After pilot 1, several threads and a waiting `reset()` were added. After pilot 2, the ticket was shortened to rules. Neither change produced a failure.

## Making it harder

More rules in the ticket didn't help, because these models follow stated rules reliably. A harder version would need requirements that show only in the code around the bus, such as existing callers that depend on undocumented behavior.
