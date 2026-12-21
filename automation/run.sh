#!/bin/sh
# Start one scheduled step from the cpp-agent-tasks clone: sh automation/run.sh
# Checks out the state branch (data only) at $AUTOMATION_STATE and runs the
# controller from this checkout of main. Prints the controller's JSON.
set -eu
REPO=$(cd "$(dirname "$0")/.." && pwd)
STATE=${AUTOMATION_STATE:-/tmp/auto-state}
git -C "$REPO" fetch -q origin claude/automation-state claude/automation-work
git -C "$REPO" worktree remove --force "$STATE" 2>/dev/null || rm -rf "$STATE"
git -C "$REPO" worktree prune
git -C "$REPO" worktree add -q -B claude/automation-state "$STATE" origin/claude/automation-state
AUTOMATION_STATE=$STATE exec python3 -I "$REPO/automation/cloud_runner.py" begin \
  --session "${CLAUDE_CODE_SESSION_ID:?no session id}" --repo "$REPO"
