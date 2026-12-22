---
name: autopilot
description: The default driver for work in this repository. Plans with the user where decisions are open, then builds, tests, reviews and opens the pull request unattended. Use for any substantial change, a ticket or a queue of tickets, "autopilot", or /autopilot.
argument-hint: "What to build, or ticket paths"
---

# Autopilot

Matt Pocock's skills settle **what** to build. pstack's `poteto-mode` then builds, tests and reviews it without stopping.

Paths are relative to `.claude/skills/`. Most pstack skills are hidden from the Skill tool: when a playbook names one, read its `SKILL.md` and follow it. Open a file only when a step needs it.

## 1. Plan

- **The request or ticket is clear:** state the scope and the proof command in a few lines, then go to step 2 without waiting.
- **Decisions are open:** follow `grill-with-docs/SKILL.md`. For work that needs several pull requests, continue with `to-spec/SKILL.md` and `to-tickets/SKILL.md`. The user confirms the plan once.
- **Too big or vague to ticket:** `wayfinder/SKILL.md` first.

## 2. Run

Read `poteto-mode/SKILL.md` and follow the playbook that matches:

| Work | Playbook |
|---|---|
| One change | Feature, Bug fix, Refactoring or Perf issue |
| One long task with a checkable finish | Autonomous run |
| Several tickets | Autopilot-stack |
| Several independent tickets, and the user told this run to merge | Autopilot-full |

Put the ticket's acceptance criteria in every brief and in the intent given to `interrogate`.

## Rules for this repository

These win over every playbook, and they apply to subagents.

- **Agent trials:** never start them, and leave `run-request.toml` and `republish-request.toml` alone, unless the user asked for a run. "Just do it" and "kick off evals" in `poteto-mode` don't cover this. The ask-first list in `docs/plan.md` still applies.
- **Merging:** stop when a pull request is ready to merge. Merge only when the user said so for this run.
- **History:** no force-push. Update a branch by merging its base, and re-check anything the merge changed. Where a playbook says rebase or `git reset --hard` on a pushed branch, merge instead.
- **Models:** `opus` for judgment, design and the hardest code, `sonnet` for other code and for workers. Panels are those two.
- **Fan-out:** at most four subagents at a time, on this machine. Verify a merge-ready change with three lanes: gates, live check, and an audit of the diff. This replaces ten-lane swarms.
- **Skip the parallel design step** (`architect`, `arena`) unless the change sets a new interface or task format. Record why it was skipped.
- **Review rounds:** two at most, then report what is still open.
- **Live check:** `verify-harness/SKILL.md` is the control skill.
- **GitHub:** where `gh pr` is refused, use `gh api` REST calls. The `watch-pr` script isn't installed. Subscribe to pull request events where the session offers that; otherwise check `commits/<sha>/check-runs`. Don't sleep in a loop.
- **Missing tools:** where `/loop` or `/goal` isn't available, keep the goal in the todo list and use the session's scheduled wake-ups.
- **Comments:** never run `no-comments` on `tasks/`. Comments there are part of the benchmark.
- **Tickets:** set `Status: claimed` on starting and `Status: resolved` when the pull request is ready.

## 3. Hand back

Report the pull requests, the proof for each, what review found, and anything open. Say how many subagents ran, so the user can judge the cost.
