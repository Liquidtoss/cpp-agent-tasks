# Automation

Reviewed, unattended development for this repository, run by an hourly Claude Code
cloud scheduled task. Adapted from Amin's `benchmark-runner` (a local cron controller)
for cloud sessions, which have no Docker and no logged-in Claude CLI.

Each run is a fresh cloud session that does at most one model step: implement,
specialist review or integration review. The controller (`cloud_runner.py`, here on
main so runs execute reviewed code) runs the tests itself, checks review receipts and
moves the workflow on:

    baseline -> implement -> test -> specialist review -> integration review -> retest -> checkpoint
                    ^           |            |                     |
                    +-----------+------------+---------------------+  if rejected

A phase is approved only when the tests pass on the exact tree and two reviews from
two other sessions approve it with no findings.

## Where things live

- `claude/automation-state`: `STATUS.md` (one screen of progress), `state.json`
  (phase, step, lease, usage ledger), `history/` (test results and review receipts,
  redacted), and the frozen `policy.json` and `plan.json`. Commits carry `[skip ci]`.
- `claude/automation-work`: the work, starting from main at init. Never merged
  automatically; review the diff before merging anything.
- `automation/policy.json`, `automation/plan.json` here: templates for a new init.

## Safeguards

- **No overlap:** a run takes a lease by pushing a state commit that must
  fast-forward. A second run is refused, and work is never pushed once a later run
  has taken over.
- **Limits:** at most one model step per run, 6 per 5 hours, 48 per 7 days, $5 per
  5 hours and $32 per 7 days of reported cost (20% held back). Each step reserves
  $1.25 and 60,000 tokens; the session then reports its own usage (get_session) and
  the controller records it. Token ceilings count input, output and cache-write
  tokens; cache reads are recorded and shown but not counted, because one step
  re-reads over a million cached tokens. Your plan's usage page is the real meter.
- **Recovery:** an interrupted step keeps its reservation and backs off 90, 180, then
  360 minutes. Three errors in a row, a fifth rejected repair, a failed baseline or a
  BLOCKED review stop automatic progress.
- **Tests:** `python3 -m unittest discover -s tests -t . -v && python3 -m harness
  validate --runs 1 --backend local`, on a `git archive` export, network off
  (`unshare -n`), credentials removed from the environment. There is no container
  sandbox in the cloud.
- **Scope:** protected paths (task graders, references, mutants, prompts, results,
  run requests, CI, this folder) can't change; the frozen plan and policy can't
  change; nothing touches main, launches agent runs or spends API credit.

## Control

    python3 -I automation/cloud_runner.py status        # with AUTOMATION_STATE=/tmp/auto-state after run.sh
    python3 -I automation/cloud_runner.py pause         # or resume

Switching off the scheduled task in Claude stops future runs.

## Tests

    python3 -I -m unittest discover -s automation -t automation -v
