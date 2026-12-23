"""Agent runs on GitHub Actions, driven by run-request.toml.

  python scripts/run_request.py plan REQUEST          check the request; print the trial matrix as JSON
  python scripts/run_request.py trial ENTRY_JSON DIR  run one trial (Docker backend) into DIR
  python scripts/run_request.py merge SRC DEST        put every trial under SRC into DEST/<task>/<agent-model>/
  python scripts/run_request.py summarize DIR         write summary.json for every <task>/<agent-model> under DIR
  python scripts/run_request.py republish REQUEST     check republish-request.toml; print run_id= and request=
  python scripts/run_request.py rubric-plan REQUEST   check rubric-request.toml; print the matrix of judging jobs

Keys come from ANTHROPIC_API_KEY and OPENAI_API_KEY (repository secrets).
"""
from __future__ import annotations

import json
import re
import sys
import tomllib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from harness.agents import make_agent  # noqa: E402
from harness.backends import make_backend  # noqa: E402
from harness.report import merge_trials, print_summary, summarize, trial_label  # noqa: E402
from harness.run import run_trial  # noqa: E402
from harness.task import find  # noqa: E402

AGENTS = {"claude-code", "codex", "reference", "noop"}
MAX_TRIALS_PER_RUN = 10


def plan(request_path: str) -> None:
    request = tomllib.loads(Path(request_path).read_text())
    cap = float(request.get("max_total_usd", 20))
    entries, claude_budget, seen = [], 0.0, set()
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
        key = (task.id, trial_label(agent, run.get("model")))
        if key in seen:
            raise SystemExit(f"run {i}: another [[run]] has the same task, agent and model; merge them")
        seen.add(key)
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
    trial_dir = Path(out_dir) / task.id / trial_label(e["agent"], e.get("model")) / f"trial-{int(e['trial']):02d}"
    record = run_trial(task, agent, make_backend("docker"), trial_dir)
    record["requested_model"] = e.get("model")
    (trial_dir / "result.json").write_text(json.dumps(record, indent=2))
    g = record["grade"]
    print(f"{task.id} / {trial_label(e['agent'], e.get('model'))} trial {e['trial']}: {'PASS' if g['passed'] else 'FAIL'} "
          f"score {g['score']:.2f}")


def republish(request_path: str) -> None:
    request = tomllib.loads(Path(request_path).read_text())
    run_id, name = int(request["run_id"]), str(request["request"])
    if not re.fullmatch(r"[A-Za-z0-9._-]+", name):
        raise SystemExit("request must be letters, digits, '.', '_' or '-'")
    print(f"run_id={run_id}")
    print(f"request={name}")


def rubric_plan(request_path: str) -> None:
    """One job per task to check the judge on, and one per <run>/<task>/<agent-model> folder to judge."""
    request = tomllib.loads(Path(request_path).read_text())
    judge, repeats = str(request["judge"]), int(request.get("repeats", 3))
    if not re.fullmatch(r"[A-Za-z0-9._-]+", judge) or not 1 <= repeats <= 5:
        raise SystemExit("judge must be a model id, and repeats 1 to 5")
    jobs = [{"kind": "qa", "target": find(t).id} for t in request.get("qa", [])]
    for path in request.get("trials", []):
        if not re.fullmatch(r"[A-Za-z0-9._-]+(/[A-Za-z0-9._-]+){2}", path) or ".." in path:
            raise SystemExit(f"{path!r} must be <run>/<task>/<agent-model> on the run-results branch")
        find(path.split("/")[1])
        jobs.append({"kind": "trials", "target": path})
    if not jobs:
        raise SystemExit("the request has no qa tasks and no trials")
    if len({j["target"] for j in jobs}) != len(jobs):
        raise SystemExit("the request names something twice")
    print(json.dumps({"include": [{**j, "judge": judge, "repeats": repeats} for j in jobs]}))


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
    elif command == "merge" and len(args) == 2:
        print(f"merged {merge_trials(Path(args[0]), Path(args[1]))} trials")
    elif command == "summarize" and len(args) == 1:
        summarize_all(args[0])
    elif command == "republish" and len(args) == 1:
        republish(args[0])
    elif command == "rubric-plan" and len(args) == 1:
        rubric_plan(args[0])
    else:
        raise SystemExit(__doc__)
