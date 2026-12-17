"""Agents: the coding agents under test, plus fixed solutions used to check graders.

- noop: leaves the starter workspace as it is (the grader must fail it)
- reference: copies in the reference solution (the grader must pass it)
- mutant:<name>: the reference with one deliberate mistake (the grader must fail it)
- claude-code: Claude Code, headless (claude -p ... --output-format stream-json)
- codex: OpenAI Codex CLI, headless (codex exec --json ...)
"""
from __future__ import annotations

import json
import os
import shutil
from dataclasses import dataclass
from pathlib import Path

from .backends import Completed
from .task import Task


@dataclass
class AgentRun:
    agent: str
    returncode: int
    seconds: float
    timed_out: bool
    final_message: str = ""
    model: str = ""          # as the agent reported it
    agent_version: str = ""
    turns: int | None = None
    cost_usd: float | None = None  # the agent's own estimate (subscription runs aren't billed)


def _overlay(src: Path, dst: Path) -> None:
    shutil.copytree(src, dst, dirs_exist_ok=True)


class NoopAgent:
    name = "noop"
    runs_code = False

    def solve(self, task: Task, workspace: Path, backend, log_dir: Path) -> AgentRun:
        return AgentRun(self.name, 0, 0.0, False, "left the starter code unchanged")


class ReferenceAgent:
    name = "reference"
    runs_code = False

    def solve(self, task: Task, workspace: Path, backend, log_dir: Path) -> AgentRun:
        _overlay(task.reference, workspace)
        return AgentRun(self.name, 0, 0.0, False, "copied the reference solution")


class MutantAgent:
    runs_code = False

    def __init__(self, mutant: str):
        self.mutant = mutant
        self.name = f"mutant:{mutant}"

    def solve(self, task: Task, workspace: Path, backend, log_dir: Path) -> AgentRun:
        if self.mutant not in task.mutants():
            raise SystemExit(f"{task.id} has no mutant {self.mutant!r} (has: {', '.join(task.mutants())})")
        _overlay(task.reference, workspace)
        _overlay(task.root / "mutants" / self.mutant, workspace)
        return AgentRun(self.name, 0, 0.0, False, f"reference with mistake {self.mutant}")


class _CliAgent:
    """A coding-agent CLI run headless in the workspace."""

    runs_code = True
    env_keys: tuple[str, ...] = ()

    def _env(self) -> dict[str, str]:
        """Pass on the first credential that is set; env_keys lists the accepted ones."""
        for key in self.env_keys:
            if os.environ.get(key):
                return {key: os.environ[key]}
        raise SystemExit(f"{self.name} needs one of {', '.join(self.env_keys)} in the environment")

    def _finish(self, run: Completed, log_dir: Path, final: str) -> AgentRun:
        (log_dir / "transcript.jsonl").write_text(run.stdout)
        (log_dir / "agent.stderr").write_text(run.stderr)
        return AgentRun(self.name, run.returncode, round(run.seconds, 1), run.timed_out, final)


class ClaudeCodeAgent(_CliAgent):
    name = "claude-code"
    # A subscription token from `claude setup-token` (Pro, Max, Team, Enterprise) or an API key.
    env_keys = ("CLAUDE_CODE_OAUTH_TOKEN", "ANTHROPIC_API_KEY")

    def __init__(self, model: str | None = None, max_budget_usd: float | None = None):
        self.model = model
        self.max_budget_usd = max_budget_usd

    def solve(self, task: Task, workspace: Path, backend, log_dir: Path) -> AgentRun:
        argv = ["claude", "-p", task.prompt(), "--output-format", "stream-json", "--verbose",
                "--dangerously-skip-permissions"]
        if self.model:
            argv += ["--model", self.model]
        if self.max_budget_usd:
            argv += ["--max-budget-usd", str(self.max_budget_usd)]
        run = backend.run_agent(task, argv, workspace, self._env(), timeout=task.time_limit_minutes * 60)
        final, info = "", {}
        for line in run.stdout.splitlines():
            try:
                event = json.loads(line)
            except json.JSONDecodeError:
                continue
            if event.get("type") == "system" and event.get("subtype") == "init":
                info["model"] = str(event.get("model", ""))
                info["agent_version"] = str(event.get("claude_code_version", ""))
            if event.get("type") == "result":
                final = str(event.get("result", ""))
                info["turns"] = event.get("num_turns")
                info["cost_usd"] = event.get("total_cost_usd")
        result = self._finish(run, log_dir, final)
        for key, value in info.items():
            setattr(result, key, value)
        return result


class CodexAgent(_CliAgent):
    name = "codex"
    env_keys = ("OPENAI_API_KEY",)
    _last_message = ".codex-last-message.txt"

    def __init__(self, model: str | None = None):
        self.model = model

    def solve(self, task: Task, workspace: Path, backend, log_dir: Path) -> AgentRun:
        # The container is the sandbox: Codex's own sandbox can't start inside one.
        # `codex exec` needs a stored login, so log in from OPENAI_API_KEY first.
        exec_args = ["--json", "--dangerously-bypass-approvals-and-sandbox", "--skip-git-repo-check",
                     "-o", self._last_message]
        if self.model:
            exec_args += ["-m", self.model]
        exec_args.append(task.prompt())
        script = ('printenv OPENAI_API_KEY | codex login --with-api-key >/dev/null 2>&1 || '
                  '{ echo "codex login failed" >&2; exit 97; }; exec codex exec "$@"')
        argv = ["sh", "-c", script, "codex", *exec_args]
        run = backend.run_agent(task, argv, workspace, self._env(), timeout=task.time_limit_minutes * 60)
        last = workspace / self._last_message
        final = last.read_text() if last.is_file() else ""
        last.unlink(missing_ok=True)
        return self._finish(run, log_dir, final)


def make_agent(spec: str, model: str | None = None, max_budget_usd: float | None = None):
    if spec == "noop":
        return NoopAgent()
    if spec == "reference":
        return ReferenceAgent()
    if spec.startswith("mutant:"):
        return MutantAgent(spec.split(":", 1)[1])
    if spec == "claude-code":
        return ClaudeCodeAgent(model, max_budget_usd)
    if spec == "codex":
        return CodexAgent(model)
    raise SystemExit(f"unknown agent {spec!r} (noop, reference, mutant:<name>, claude-code, codex)")
