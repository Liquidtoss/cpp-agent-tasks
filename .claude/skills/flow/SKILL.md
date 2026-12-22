---
name: flow
description: The plan, build, test, review and ship cycle for this repository. Use when asked to plan, build, change, fix or optimize a task, the harness or the workflows, or for /flow.
argument-hint: "What to plan or build, or a ticket path"
---

# Flow

Matt Pocock's skills decide **what** to build. pstack's skills **prove** it. One skill drives each stage.

Skill paths below are relative to `.claude/skills/`. Some are hidden from the Skill tool, so read the `SKILL.md` and follow it. Open a skill only when its stage starts.

## Pick the route

- **Small and clear** (one obvious change): Build, Test, Review, Ship.
- **A bug or a slowdown**: `diagnosing-bugs/SKILL.md`, then Test, Review, Ship.
- **Open decisions**: start at Plan.
- **Too big for one session**: `wayfinder/SKILL.md`, then Plan.
- **"What could be better?"**: `improve-codebase-architecture/SKILL.md`, then Plan for the candidate the user picks.

Start at Build when given a ticket.

## 1. Plan

1. Grill: `grill-with-docs/SKILL.md`. Look up facts yourself and ask the user only for decisions. Use `prototype` when running something would settle a question.
2. Spec: `to-spec/SKILL.md`, for work that needs more than one session.
3. Tickets: `to-tickets/SKILL.md`. Give each ticket a **Proof** line: the exact command that shows it works, and the expected result.

**Gate:** the user confirms the plan. This is the only routine stop. After it, continue to a pull request without asking about reversible steps.

## 2. Build

- Work one ticket at a time, each in a fresh session, from the ticket and its spec alone.
- Write the code yourself. Don't start parallel implementers unless the user asks.
- For a bug with a cheap test path, use `tdd`: the failing test comes first.
- For a benchmark task, read `docs/writing-tasks.md` first.

## 3. Test

Follow `verify-harness/SKILL.md`, and run the ticket's Proof line. Apply `principle-prove-it-works/SKILL.md`. When you add or change tests, also apply `principle-test-behavior-not-implementation/SKILL.md`.

When a check fails, fix the cause (`principle-fix-root-causes/SKILL.md`) and re-run only what failed.

## 4. Review

Size the review to the change:

| Change | Review |
|---|---|
| Docs or comments only | Read the diff yourself |
| Small code change | `interrogate` with one reviewer |
| Grader, hidden tests, mutants, harness, workflows, or a large diff | `interrogate` with both reviewers |

- Put the ticket's acceptance criteria in the stated intent, so reviewers also check for missing and unrequested behavior.
- Add `blast-radius` when a change could affect recorded results, a protected file, or anything that starts a workflow.
- Check each finding against the code. Fix the **Act on** list, then repeat Test. Dismiss the rest with a reason.
- Do at most two review rounds. If an **Act on** finding is still open after that, stop and tell the user.

## 5. Ship

1. Commit on the working branch and open a pull request with the proof output, the review verdict and anything left open. Mark the ticket `resolved`.
2. Fix CI failures and review comments the same way: check the claim, fix the cause, re-run what failed.
3. The user merges.

After a run that went badly, offer `retro/SKILL.md`.

## Always stop and ask

- Before starting agent trials. A change to `run-request.toml` on `main` starts paid runs, so leave that file alone unless the user asked for a run.
- Before anything on the ask-first list in `docs/plan.md`.

## Keep usage low

- Send test and build output to a file and read the summary or the failing part.
- Search before reading, and read the part of a file you need.
- Use a subagent only where a stage calls for one.
