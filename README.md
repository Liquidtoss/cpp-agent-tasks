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
  FAILURES.md        why agents fail, from sampled transcripts
```

The grader prints one line per check (`CHECK <name> PASS` or `CHECK <name> FAIL <reason>`). The harness adds a protected-files check: if the agent edits a file it was told not to touch, the trial scores 0. Score is the fraction of checks passed; a trial passes when every check does.

## Grader QA

A task is ready only when `python -m harness validate` passes:

- the reference solution passes every check on every repeated run (the grader is deterministic for correct code);
- the untouched starter fails;
- every mutant fails on every run (the grader catches realistic mistakes, not just missing code).

CI runs this on every push, on the runner and inside each task's Docker image.

## Tasks

| Task | What the agent must do | Checks | Mutants |
|---|---|---|---|
| [`arbiter-stuck-owner`](tasks/arbiter-stuck-owner) | Make a shared-lift arbiter grant in claim order, add leases with heartbeats, recover from a stacker that dies holding the lift, and reject stale releases, without touching callers owned by other teams | 21 | 9 |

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

Early. The harness and the first task are in place, and the first task's grader passes QA. Agent runs, failure analysis and more tasks are next; the full roadmap is in [docs/plan.md](docs/plan.md):

- [x] Task format, Python harness and grader QA
- [x] Task 1: lift arbiter with stuck-owner recovery
- [ ] First agent runs (Claude Code, Codex), 10 or more trials each, and failure analysis
- [ ] Tasks on memory lifetime, protocols and inference serving
- [ ] A held-out private set, so published tasks leaking into training data don't end the evaluation

## License

MIT
