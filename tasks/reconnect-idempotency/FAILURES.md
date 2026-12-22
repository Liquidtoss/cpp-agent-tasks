# Failure analysis: reconnect-idempotency

**No failures in the final run: Sonnet 5.6 and Opus 5.6 both passed 10 of 10 trials. Two pilot failures turned out to be a flaw in the grader.**

The final run was fixed in advance: 10 trials per model, Claude Code 2.1.355, December 22, 2026, each in a fresh container. Per-trial data: `results/2026-12-22-reconnect-idempotency-claude-code-*.json`. Pilot trials aren't counted.

| Model | Passed | 95% Wilson | Mean turns | Mean time | Cost per trial |
|---|---|---|---|---|---|
| claude-sonnet-5-6 | 10/10 | 72% to 100% | 7.1 | 4.9 min | $0.56 |
| claude-opus-5-6 | 10/10 | 72% to 100% | 6.4 | 5.2 min | $1.12 |

## The grader flaw (pilot 3)

Both Opus trials failed `forgetting_while_waiting`, and both Sonnet trials passed. It looked like a difference between the models. It wasn't:

- Both Opus solutions add a record to the journal when they forget a session. The ticket allows that: "What your records look like is up to you".
- The check made journal records safe one at a time, and assumed that forgetting a session adds none. With the extra record, the `Welcome` it waited for was still one step away.

The check now makes every record but the newest safe, so it accepts both designs. Both solutions then pass every check, and all 29 mutants still fail. The final run used the fixed grader (commit `77d8886`).

**Lesson:** two failures with the same message are a reason to suspect the check first.

## Why it is solved

- **Random simulations.** 19 of 20 trials added randomized tests, mostly of both ends with broken connections and restarts. They find real bugs. Sonnet, `five-tasks-final-4` trial 05: "It found one real bug in my first version: a late `Hello` from an older connection could take over the session and leave commands hanging."
- **They question the interface.** The same trial flags that `ports.hpp` promises only that connection numbers are new, not that they go up, and asks for that to be confirmed.

## Pilots

Pilots 1 and 2: all 8 trials passed. Restarts and the journal were added after pilot 1, and the ticket was shortened to rules after pilot 2. Pilot 3: 2 of 4 as recorded, 4 of 4 with the fixed grader.
