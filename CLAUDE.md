# Working on this repository

Rules for any coding agent (Claude Code, Codex) that builds or changes tasks or the harness here.

## Plan

`docs/plan.md` is the roadmap: work through it in order, tick boxes as you go, and follow its budget and safety rules.

## Tasks

- Read `docs/writing-tasks.md` before adding or changing a task.
- **Nothing from `hidden/` may reach the agent.** Hidden tests, the grade script, the reference solution and the mutants never go into `workspace/`. `python -m harness validate` checks for leaked file names.
- **The prompt must state everything the grader checks.** Exact names, codes, signatures and boundaries go in the prompt or the workspace docs. A check on a detail the agent couldn't know is a flaw in the task, not a model failure.
- **Graders must be deterministic for correct code.** Use injected clocks instead of real time, run each check in its own process with a timeout, and repeat a scenario when it depends on thread timing.
- **Every task ships with mutants**: the reference with one realistic mistake each. Each must fail on every run.
- A task is done only when `python -m harness validate <task> --runs 3` reports VALID.
- After agent runs, record why they fail in the task's `FAILURES.md`, with transcript excerpts, from at least 10 trials per agent.

## Harness

- Python 3.11+, standard library only.
- Run `python -m unittest discover -s tests -t .` after changing the harness.
- Agents that run commands (Claude Code, Codex) run in Docker. The local backend is for writing and checking tasks.

## Repository

- Don't commit `runs/`; it holds raw transcripts. Curated results go in `results/`.
- Never commit API keys or tokens.

## Agent skills

The workflow skills are not in this repository. They come from three plugins on the owner's Claude account: `factory`, `pstack` and `mattpocock-skills`. If a session doesn't list them, work without them and say so.

- Use `/factory:lite` for a routine change. Use `/factory:autopilot` for hard or new work, or when Lite hands a job up.
- Prove a change with the `verify-harness` skill (`.claude/skills/verify-harness/SKILL.md`).
- Never without the user's word in this run: starting agent trials, or changing `run-request.toml`, `republish-request.toml` or `rubric-request.toml`. A change to one of them on `main` starts paid runs, and `rubric-request.toml` does so on `claude/**` branches too. The ask-first list in `docs/plan.md` applies to every skill.
- Never run a comment-removing skill such as `no-comments` on `tasks/`. Comments there are part of the benchmark.
- For a benchmark task, read `docs/writing-tasks.md` first.
- Specs and tickets are Markdown files in `.scratch/`. See `docs/agents/issue-tracker.md`.
- Glossary and decision records: see `docs/agents/domain.md`.
