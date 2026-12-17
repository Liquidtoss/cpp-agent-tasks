"""Agent runs on GitHub Actions, driven by run-request.toml.

  python scripts/run_request.py plan REQUEST          check the request; print the trial matrix as JSON
  python scripts/run_request.py trial ENTRY_JSON DIR  run one trial (Docker backend) into DIR
  python scripts/run_request.py summarize DIR         write summary.json for every <task>/<agent> under DIR

Keys come from ANTHROPIC_API_KEY and OPENAI_API_KEY (repository secrets).
"""
from __future__ import annotations

import json
import sys
import tomllib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from harness.agents import make_agent  # noqa: E402
from harness.backends import make_backend  # noqa: E402
from harness.report import print_summary, summarize  # noqa: E402
from harness.run import run_trial  # noqa: E402
from harness.task import find  # noqa: E402

AGENTS = {"claude-code", "codex", "reference", "noop"}
MAX_TRIALS_PER_RUN = 10


def plan(request_path: str) -> None:
    request = tomllib.loads(Path(request_path).read_text())
    cap = float(request.get("max_total_usd", 20))
    entries, claude_budget = [], 0.0
    for i, run in enumerate(request.get("run", []), 1):
        task, agent = find(run["task"]), run["agent"]
        trials = int(run.get("trials", 1))
        if agent not in AGENTS and not agent.startswith("mutant:"):
            raise SystemExit(f"run {i}: unknown agent {agent!r}")
        if not 1 <= trials <= MAX_TRIALS_PER_RUN:
            raise SystemExit(f"run {i}: trials must be 1 to {MAX_TRIALS_PER_RUN}")
        budget = run.get("max_budget_usd")
        if agent == "claude-code":
            if budget is None:
                raise SystemExit(f"run {i}: claude-code runs need max_budget_usd (per trial)")
            claude_budget += trials * float(budget)
        for t in range(1, trials + 1):
            entries.append({"task": task.id, "agent": agent, "trial": t, "model": run.get("model"),
                            "max_budget_usd": budget})
    if not entries:
        raise SystemExit("the request has no [[run]] entries")
    if claude_budget > cap:
        raise SystemExit(f"Claude Code budget ${claude_budget:.2f} is over max_total_usd ${cap:.2f}")
    print(json.dumps({"include": entries}))


def trial(entry_json: str, out_dir: str) -> None:
    e = json.loads(entry_json)
    task = find(e["task"])
    agent = make_agent(e["agent"], e.get("model"), e.get("max_budget_usd"))
    trial_dir = Path(out_dir) / task.id / e["agent"].replace(":", "-") / f"trial-{int(e['trial']):02d}"
    record = run_trial(task, agent, make_backend("docker"), trial_dir)
    record["requested_model"] = e.get("model")
    (trial_dir / "result.json").write_text(json.dumps(record, indent=2))
    g = record["grade"]
    print(f"{task.id} / {e['agent']} trial {e['trial']}: {'PASS' if g['passed'] else 'FAIL'} "
          f"score {g['score']:.2f}")


def summarize_all(root: str) -> None:
    for agent_dir in sorted(p for p in Path(root).glob("*/*") if p.is_dir()):
        if any(agent_dir.glob("trial-*/result.json")):
            print_summary(summarize(agent_dir))


if __name__ == "__main__":
    command, *args = sys.argv[1:] or ["help"]
    if command == "plan" and len(args) == 1:
        plan(args[0])
    elif command == "trial" and len(args) == 2:
        trial(*args)
    elif command == "summarize" and len(args) == 1:
        summarize_all(args[0])
    else:
        raise SystemExit(__doc__)
