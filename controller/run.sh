#!/bin/sh
# Start one scheduled step. Usage: sh run.sh /path/to/cpp-agent-tasks-clone
# Prints the controller's JSON: action idle/stopped, or a model step with its assignment.
set -eu
REPO=$(cd "${1:-.}" && pwd)
STATE=/tmp/auto-state
git -C "$REPO" fetch -q origin claude/automation-state claude/automation-work
git -C "$REPO" worktree remove --force "$STATE" 2>/dev/null || rm -rf "$STATE"
git -C "$REPO" worktree prune
git -C "$REPO" worktree add -q -B claude/automation-state "$STATE" origin/claude/automation-state
git -C "$STATE" branch -q --set-upstream-to=origin/claude/automation-state
exec python3 -I "$STATE/controller/cloud_runner.py" begin --session "${CLAUDE_CODE_SESSION_ID:?no session id}" --repo "$REPO"
