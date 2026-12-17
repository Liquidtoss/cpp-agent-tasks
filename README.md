# Automation state (cloud)

Checkpoints for the reviewed, unattended development of cpp-agent-tasks, adapted
from `benchmark-runner` (Amin's Mac, `~/Documents/Projects/benchmark-runner.zip`)
for Claude Code cloud scheduled tasks. This branch never merges into `main`.

- `STATUS.md`: one-screen progress, rewritten on every step.
- `state.json`: the workflow state (phase, step, lease, usage ledger). Edit only via the controller.
- `history/`: test results and review receipts, one JSON file each (redacted).
- `policy.json`, `plan.json`: frozen at init; the controller refuses to run if they change.
- Work happens on `claude/automation-work`, which starts from `main` at init.

## How a run works

An hourly scheduled task starts a fresh cloud session that runs `controller/run.sh`.
The controller takes a lease (a commit on this branch that must fast-forward, so two
runs can't both hold it), runs any due tests itself, and hands out at most one model
step: implement, specialist review or integration review. A phase is approved only
when the tests pass on the exact tree and two reviews from two other sessions approve
it with no findings. Then the tests run again and the phase checkpoints.

    baseline -> implement -> test -> specialist review -> integration review -> retest -> checkpoint
                    ^           |            |                     |
                    +-----------+------------+---------------------+  if rejected

Tests: `python3 -m unittest discover -s tests -t . -v && python3 -m harness validate --runs 1 --backend local`,
on a `git archive` export of the work commit, network off (`unshare -n`), credentials
removed from the environment. Cloud sessions have no Docker, so there is no container
sandbox; the cloud session itself is the isolation boundary.

## Limits

At most one model step per run, 6 per 5 hours and 48 per 7 days, with an estimated
$1.25 / 60,000 tokens reserved per step against $5 / 240k per 5 h and $32 / 1.5M per
7 days (20% held back). These are counts of this controller's steps. A cloud session
can't read its own token meter, so usage is the reservation, not a measurement; the
real meter is your plan's usage page. No API key, overage or paid trial is used.

Errors back off 90, 180, then 360 minutes. Three errors in a row, a fifth rejected
repair, a failed baseline or a BLOCKED review stop automatic progress.

## Control

From a session with this repo:

    sh controller/run.sh .            # what the scheduled task runs
    python3 -I controller/cloud_runner.py status
    python3 -I controller/cloud_runner.py pause    # or resume

Pausing or deleting the scheduled task in Claude stops future runs.

## Tests

    python3 -I -m unittest discover -s controller -t controller -v
