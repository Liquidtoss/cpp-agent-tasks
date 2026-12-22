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

- Drive substantial changes with the `autopilot` skill (`.claude/skills/autopilot/SKILL.md`). Use `flow` for small ones, or when the user asks for the cheaper route.
- Specs and tickets are Markdown files in `.scratch/`. See `docs/agents/issue-tracker.md`.
- Glossary and decision records: see `docs/agents/domain.md`.
- Sources and local changes: `.claude/skills/SOURCES.md`.
