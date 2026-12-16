"""Running trials: an agent attempts a task in a fresh workspace, then the grader scores it."""
from __future__ import annotations

import json
import shutil
import subprocess
import time
from dataclasses import asdict
from pathlib import Path

from .grade import grade
from .task import Task

_GIT = ["git", "-c", "user.name=harness", "-c", "user.email=harness@localhost"]


def fresh_workspace(task: Task, dest: Path) -> Path:
    """Copy the starter repo and commit it, so the agent's changes can be diffed."""
    shutil.copytree(task.workspace, dest)
    for args in (["init", "-q"], ["add", "-A"], ["commit", "-q", "-m", "starter"]):
        subprocess.run([*_GIT, *args], cwd=dest, check=True, capture_output=True)
    return dest


def changes(workspace: Path) -> str:
    """Everything the agent changed, including new files, as a diff against the starter."""
    subprocess.run([*_GIT, "add", "-A"], cwd=workspace, check=True, capture_output=True)
    proc = subprocess.run([*_GIT, "diff", "--cached", "--stat", "-p"], cwd=workspace,
                          capture_output=True, text=True, errors="replace")
    return proc.stdout


def run_trial(task: Task, agent, backend, trial_dir: Path) -> dict:
    trial_dir.mkdir(parents=True, exist_ok=True)
    workspace = fresh_workspace(task, trial_dir / "workspace")
    started = time.time()
    agent_run = agent.solve(task, workspace, backend, trial_dir)
    (trial_dir / "changes.diff").write_text(changes(workspace))
    (trial_dir / "final_message.md").write_text(agent_run.final_message)
    result = grade(task, workspace, backend, trial_dir / "grade")
    record = {
        "task": task.id,
        "agent": agent.name,
        "backend": backend.name,
        "started": time.strftime("%Y-%m-%dT%H:%M:%S", time.localtime(started)),
        "agent_run": asdict(agent_run),
        "grade": result.to_dict(),
    }
    (trial_dir / "result.json").write_text(json.dumps(record, indent=2))
    return record


def run_trials(task: Task, agent, backend, trials: int, runs_dir: Path,
               allow_host_agents: bool = False) -> Path:
    if agent.runs_code and backend.name != "docker" and not allow_host_agents:
        raise SystemExit(f"{agent.name} runs arbitrary commands; use --backend docker "
                         "(or --allow-host-agents if this machine is disposable)")
    stamp = time.strftime("%Y%m%d-%H%M%S")
    run_dir = runs_dir / task.id / f"{stamp}-{agent.name.replace(':', '-')}"
    for i in range(1, trials + 1):
        record = run_trial(task, agent, backend, run_dir / f"trial-{i:02d}")
        g = record["grade"]
        verdict = "PASS" if g["passed"] else "FAIL"
        failed = [c["name"] for c in g["checks"] if not c["passed"]]
        print(f"  trial {i}/{trials}: {verdict} score {g['score']:.2f}"
              + (f"  failed: {', '.join(failed)}" if failed else ""), flush=True)
    return run_dir
