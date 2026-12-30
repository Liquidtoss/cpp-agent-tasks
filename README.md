# cpp-agent-tasks

Take-home-sized C++ systems tasks for evaluating coding agents, with hidden graders backed by sanitizers.

Most coding-agent benchmarks are Python, and C++ is thin even in the multilingual ones. These tasks cover the kind of C++ where agents fail quietly: memory lifetime, concurrency, protocols, timing and performance. Each task is a small, realistic codebase with a ticket, its own conventions, and code the agent isn't allowed to touch. Several sources of difficulty are combined in one task.

## What a task is

```
tasks/<id>/
  task.toml          metadata, protected files, and every check the grader reports
  prompt.md          the ticket the agent gets
  workspace/         the starter repository the agent works in
  environment/       Dockerfile for the agent and the grader
  hidden/            hidden tests and grade.sh; never shown to the agent
  reference/         files that make a correct solution when copied over the workspace
  mutants/<name>/    the reference with one deliberate mistake; the grader must fail each
  rubric.md          what an LLM grader should check beyond the tests
  rubric_qa/         what the rubric judge must conclude about the reference and some mutants
  FAILURES.md        why agents fail, from sampled transcripts
```

The grader prints one line per check (`CHECK <name> PASS` or `CHECK <name> FAIL <reason>`). The harness adds a protected-files check: if the agent edits a file it was told not to touch, the trial scores 0. Score is the fraction of checks passed; a trial passes when every check does.

## Grader QA

A task is ready only when `python -m harness validate` passes:

- the reference solution passes every check on every repeated run (the grader is deterministic for correct code);
- the untouched starter fails;
- every mutant fails on every run (the grader catches realistic mistakes, not just missing code).

CI runs this on every push, on the runner and inside each task's Docker image.

## Rubric grading

Tests decide pass/fail. `rubric.md` covers what tests can't check well (conventions, open decisions flagged, scope), and a judge model scores it:

```sh
CLAUDE_CODE_OAUTH_TOKEN=... python -m harness rubric runs/arbiter-stuck-owner/<run>   # writes trial-NN/rubric.json
CLAUDE_CODE_OAUTH_TOKEN=... python -m harness rubric-qa arbiter-stuck-owner          # judge QA
```

With a subscription token the judge is Claude Code without any tools. With `ANTHROPIC_API_KEY` it is the Messages API. On GitHub Actions, committing a `rubric-request.toml` (see `rubric-request.example.toml`) to `main` starts the `rubric-runs` workflow, which judges trials from the `run-results` branch.

- The judge gets the ticket, the rubric, the workspace's CONTRIBUTING.md, the agent's diff (build output and binaries left out) and its final message. It scores each item 0 (no), 1 (partly) or 2 (yes) with a quote, as JSON constrained by a schema. Quotes that don't appear in the diff or message are reported.
- Each trial is judged 3 times (`--runs`). The median per item is reported, and items whose scores disagree are flagged. Current Claude models don't accept `temperature`, so repeating the judgment is what gives stability.
- The judge model is `claude-opus-5-6` by default (`--model` or `RUBRIC_MODEL` to change it).
- **Scores.** The rubric score is the sum of item medians over the maximum (2 per item). The combined score is `0.8 × procedural score + 0.2 × rubric score`. Pass/fail never depends on the rubric. `python -m harness report` shows both once trials have been judged.
- **Rubric QA** (`rubric_qa/expectations.toml`): the judge must give the reference, with a good final message, top marks on the items it meets, and must mark down the matching item for mutants that break a convention (for example 0 for `raise_under_lock` on "faults outside the lock"), even though they come with the reference's message. The reference with a message that flags nothing must score 0 on open decisions.

## Tasks

| Task | What the agent must do | Checks | Mutants |
|---|---|---|---|
| [`arbiter-stuck-owner`](tasks/arbiter-stuck-owner) | Make a shared-lift arbiter grant in claim order, add leases with heartbeats, recover from a stacker that dies holding the lift, and reject stale releases, without touching callers owned by other teams | 21 | 9 |
| [`event-bus-reentrancy`](tasks/event-bus-reentrancy) | Make an event bus safe when handlers unsubscribe, subscribe, publish or destroy the bus while several threads publish, with a `reset()` that waits for other threads but never deadlocks, and no heap allocation per publish | 36 | 16 |
| [`reconnect-idempotency`](tasks/reconnect-idempotency) | Make both ends of a command link safe across broken connections and restarts of the machine, with a journal that is written in the background, so that no command runs twice and every command ends exactly once | 36 | 29 |
| [`crash-safe-config`](tasks/crash-safe-config) | Migrate a configuration to two files that must always change together, with backup and rollback, so that a power failure or disk error at any step never loses or mixes settings | 25 | 19 |
| [`paged-kv-cache`](tasks/paged-kv-cache) | Share the blocks of an LLM KV cache between sequences: copy on write, a prefix cache that survives hash collisions, exact eviction, calls that succeed or change nothing, and device copies that finish later | 32 | 23 |

`HARNESS_TASKS_DIR=<folder>` runs the same commands on tasks kept somewhere else, such as a private held-out set.

## Results

10 trials per model on each task, December 22, 2026, with Claude Code. Details, limits and the pilots are in [docs/results.md](docs/results.md).

| Task | Sonnet 5.6 | Opus 5.6 |
|---|---|---|
| `arbiter-stuck-owner` | 10/10 | 10/10 |
| `event-bus-reentrancy` | 10/10 | 10/10 |
| `reconnect-idempotency` | 10/10 | 10/10 |
| `crash-safe-config` | 8/10 | 10/10 |
| `paged-kv-cache` | 10/10 | 10/10 |

- **Both failures are real crash-recovery bugs.** In one, a deleted commit marker comes back after a power failure and makes the store install a half-written file ([analysis](tasks/crash-safe-config/FAILURES.md)).
- **The models improved within one generation.** On the unchanged lift task, Sonnet 5.5 passed 57% and Opus 5.5 passed 76% of 175 trials. All their failures are one lost wake-up that ThreadSanitizer can't see ([analysis](tasks/arbiter-stuck-owner/FAILURES.md)).
- **Agents tested the graders too.** All 6 failures in the pilots were flaws in the graders of two tasks, found because independent solutions failed in the same way.

## Running

Requires Python 3.11+, and either Docker or a local GCC 13 / Clang 18 toolchain with sanitizers.

```sh
python -m harness list
python -m harness validate --runs 3 --backend local     # grader QA
python -m unittest discover -s tests -t .               # harness tests

# Agents run in the task's Docker image (agent CLIs are added on top of it).
ANTHROPIC_API_KEY=... python -m harness run arbiter-stuck-owner --agent claude-code --trials 10
OPENAI_API_KEY=...    python -m harness run arbiter-stuck-owner --agent codex --trials 10
python -m harness report runs/arbiter-stuck-owner/<run>
```

Each trial keeps the transcript, the agent's final message, a diff of its changes and the grader's output under `runs/`.

### Agent runs on GitHub Actions

With the repository secret `CLAUDE_CODE_OAUTH_TOKEN` (a Claude subscription token from `claude setup-token`) or `ANTHROPIC_API_KEY`, plus `OPENAI_API_KEY` for Codex, committing a `run-request.toml` (see `run-request.example.toml`) to `main` starts the `agent-runs` workflow. It runs one job per trial in Docker, caps Claude Code spend per trial and per request, and pushes transcripts, diffs, grades and summaries to the `run-results` branch. Each trial lands in `<task>/<agent>-<model>/trial-NN`. To publish an earlier run's trials again, commit its run id in `republish-request.toml`.

ThreadSanitizer needs `sudo sysctl vm.mmap_rnd_bits=28` on recent Linux kernels.

## Status

Five tasks, one from each of five areas: concurrency, memory lifetime, protocols, durability and inference serving. The roadmap is in [docs/plan.md](docs/plan.md):

- [x] Task format, Python harness and grader QA
- [x] Task 1: lift arbiter with stuck-owner recovery
- [x] First agent runs on task 1 (Claude Code) and failure analysis
- [x] Tasks on memory lifetime, protocols, durability and inference serving
- [x] Claude Code runs on all five tasks, 10 trials per model, and failure analysis
- [x] Two held-out tasks, kept private so that published tasks leaking into training data don't end the evaluation (three more planned)

## License

MIT
