#!/bin/sh
# Push a merged results folder to the run-results branch as a new folder.
# Usage (in CI): sh scripts/publish_results.sh MERGED_DIR DEST_NAME
set -eu
merged=$1
dest=$2

git config user.name "agent-runs"
git config user.email "agent-runs@users.noreply.github.com"
if git fetch --depth=1 origin run-results; then
  git worktree add results-branch FETCH_HEAD
  git -C results-branch checkout -B run-results
else
  git worktree add --orphan -b run-results results-branch
fi
if [ -e "results-branch/$dest" ]; then
  echo "run-results already has $dest" >&2
  exit 1
fi
mkdir -p "results-branch/$dest"
cp -r "$merged"/. "results-branch/$dest/"
git -C results-branch add -A
git -C results-branch commit -q -m "Results: $dest"
git -C results-branch push origin run-results

summary=${GITHUB_STEP_SUMMARY:-/dev/null}
echo "Results in run-results/$dest" >> "$summary"
if [ -f "$merged/SUMMARY.txt" ]; then cat "$merged/SUMMARY.txt" >> "$summary"; fi
