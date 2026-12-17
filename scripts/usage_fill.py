"""Decide the next benchmark batch that keeps the plan's 5-hour usage window near a target.

Claude Code transcripts on the run-results branch carry rate_limit_event lines with the
plan's five_hour and seven_day utilization. This reads the newest run's last reading and
picks a batch of arbiter-stuck-owner trials that should stay under the target.

  python scripts/usage_fill.py [--target 0.70] [--weekly-cap 0.85] [--apply]

Prints one JSON line: {"action": "run" | "wait", "sonnet": n, "opus": n, ...}.
With --apply and action "run", rewrites run-request.toml; commit and push it to main
to start the batch. Run after `git fetch origin main run-results`.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import time

# Calibrated on runs 20261217-231307 and -233455 (share of the 5-hour window per trial).
PER_TRIAL = {"sonnet": 0.012, "opus": 0.022}
BATCHES = [(10, 10), (5, 5), (5, 0), (2, 0)]
IN_PROGRESS_MINUTES = 90


def git(*args: str) -> str:
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout


def pending_request() -> str | None:
    """The newest run request on main whose results haven't landed yet, if it is recent."""
    sha, when = git("log", "-1", "--format=%h %ct", "origin/main", "--", "run-request.toml").split()
    runs = git("ls-tree", "--name-only", "origin/run-results").split()
    if any(r.endswith("-" + sha[:7]) for r in runs):
        return None
    if time.time() - int(when) > IN_PROGRESS_MINUTES * 60:
        return None  # treat as failed and move on
    return sha


def latest_reading() -> dict | None:
    runs = sorted(r for r in git("ls-tree", "--name-only", "origin/run-results").split() if r[:8].isdigit())
    for run in reversed(runs):
        best = None
        for path in git("ls-tree", "-r", "--name-only", "origin/run-results", run).split():
            if not path.endswith("transcript.jsonl"):
                continue
            for line in git("show", f"origin/run-results:{path}").splitlines():
                if '"rate_limit_event"' not in line:
                    continue
                try:
                    windows = json.loads(line)["rate_limit_info"]["unifiedWindows"]
                    five, week = windows["five_hour"], windows["seven_day"]
                except (KeyError, ValueError):
                    continue
                if best is None or five["utilization"] >= best["five_hour"]:
                    best = {"run": run, "five_hour": five["utilization"], "five_resets": five["resetsAt"],
                            "seven_day": week["utilization"], "seven_resets": week["resetsAt"]}
        if best:
            return best
    return None


def decide(target: float, weekly_cap: float) -> dict:
    pending = pending_request()
    if pending:
        return {"action": "wait", "reason": f"run request {pending} still running"}
    r = latest_reading() or {}
    now = time.time()
    five = r.get("five_hour", 0.0) if now < r.get("five_resets", 0) else None
    week = r.get("seven_day", 0.0) if now < r.get("seven_resets", 0) else 0.0
    out = {"five_hour": five, "seven_day": week, "reading_from": r.get("run")}
    if week >= weekly_cap:
        return {**out, "action": "wait", "reason": f"weekly usage {week:.0%} at or over cap {weekly_cap:.0%}"}
    if five is None:
        # The window reset since the last reading, so usage is unknown (Amin may have used some):
        # run a small batch to get a fresh reading.
        return {**out, "action": "run", "sonnet": 5, "opus": 5, "reason": "window reset; small batch to read usage"}
    for sonnet, opus in BATCHES:
        cost = sonnet * PER_TRIAL["sonnet"] + opus * PER_TRIAL["opus"]
        if five + cost <= target:
            return {**out, "action": "run", "sonnet": sonnet, "opus": opus,
                    "reason": f"{five:.0%} + ~{cost:.0%} <= {target:.0%}"}
    return {**out, "action": "wait", "reason": f"5-hour usage {five:.0%} is near target {target:.0%}"}


def write_request(sonnet: int, opus: int) -> None:
    name = time.strftime("usage-auto-%Y%m%d-%H%M", time.gmtime())
    parts = ["# Agent runs on GitHub Actions. Committing a change to this file on main starts\n"
             "# the agent-runs workflow; results are pushed to the run-results branch.\n"
             "# See run-request.example.toml for the format. Written by scripts/usage_fill.py.\n\n"
             f'request = "{name}"\nmax_total_usd = 20\n']
    for model, n, cap in (("claude-sonnet-5-5", sonnet, 0.75), ("claude-opus-5-5", opus, 1.25)):
        if n:
            parts.append(f'\n[[run]]\ntask = "arbiter-stuck-owner"\nagent = "claude-code"\n'
                         f'model = "{model}"\ntrials = {n}\nmax_budget_usd = {cap}\n')
    with open("run-request.toml", "w") as f:
        f.write("".join(parts))


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--target", type=float, default=0.70)
    p.add_argument("--weekly-cap", type=float, default=0.85)
    p.add_argument("--apply", action="store_true")
    a = p.parse_args()
    d = decide(a.target, a.weekly_cap)
    if a.apply and d["action"] == "run":
        write_request(d["sonnet"], d["opus"])
    print(json.dumps(d))


if __name__ == "__main__":
    main()
