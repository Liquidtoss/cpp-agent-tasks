"""Where commands run: directly on this machine, or in a Docker container.

Agents edit a workspace; the grader runs tests/hidden checks against it. Both
backends take host paths and return a Completed result.
"""
from __future__ import annotations

import os
import shutil
import subprocess
import threading
import time
from dataclasses import dataclass
from pathlib import Path

from .task import REPO_ROOT, Task

AGENTS_DOCKERFILE = REPO_ROOT / "harness" / "images" / "agents.Dockerfile"


@dataclass
class Completed:
    returncode: int
    stdout: str
    stderr: str
    seconds: float
    timed_out: bool


def _run(argv: list[str], *, cwd: Path | None, env: dict[str, str] | None, timeout: int) -> Completed:
    start = time.monotonic()
    try:
        proc = subprocess.run(argv, cwd=cwd, env=env, capture_output=True, text=True,
                              errors="replace", timeout=timeout)
        return Completed(proc.returncode, proc.stdout, proc.stderr, time.monotonic() - start, False)
    except subprocess.TimeoutExpired as e:
        out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        err = e.stderr.decode(errors="replace") if isinstance(e.stderr, bytes) else (e.stderr or "")
        return Completed(-1, out, err, time.monotonic() - start, True)


class LocalBackend:
    """Runs everything on this machine. For writing and checking tasks; agents with
    shell access should run in DockerBackend instead."""

    name = "local"

    def run_agent(self, task: Task, argv: list[str], workspace: Path, env: dict[str, str], timeout: int) -> Completed:
        return _run(argv, cwd=workspace, env={**os.environ, **env}, timeout=timeout)

    def run_grader(self, task: Task, workspace: Path, out_dir: Path, timeout: int) -> Completed:
        out_dir.mkdir(parents=True, exist_ok=True)
        argv = ["bash", str(task.grade_script), str(workspace), str(task.hidden), str(out_dir)]
        return _run(argv, cwd=out_dir, env=dict(os.environ), timeout=timeout)


class DockerBackend:
    """Runs agents and graders in a container built from the task's Dockerfile.

    The workspace is mounted at /work. The grader also gets the hidden folder
    read-only at /hidden, and runs without network access.
    """

    name = "docker"

    def __init__(self, docker: str = "docker"):
        if shutil.which(docker) is None:
            raise SystemExit(f"{docker} not found; use --backend local")
        self.docker = docker
        self._built: dict[str, str] = {}
        self._building = threading.Lock()  # validate runs trials at once

    def _image(self, task: Task, agents: bool) -> str:
        with self._building:
            return self._build(task, agents)

    def _build(self, task: Task, agents: bool) -> str:
        key = f"{task.id}:{'agents' if agents else 'base'}"
        if key in self._built:
            return self._built[key]
        base = f"cpp-agent-tasks/{task.id}:latest"
        if "base:" + task.id not in self._built:
            self._check([self.docker, "build", "-q", "-t", base, "-f", str(task.dockerfile),
                         str(task.dockerfile.parent)])
            self._built["base:" + task.id] = base
        tag = base
        if agents:
            tag = f"cpp-agent-tasks/{task.id}:agents"
            self._check([self.docker, "build", "-q", "-t", tag, "--build-arg", f"BASE={base}",
                         "-f", str(AGENTS_DOCKERFILE), str(AGENTS_DOCKERFILE.parent)])
        self._built[key] = tag
        return tag

    @staticmethod
    def _check(argv: list[str]) -> None:
        proc = subprocess.run(argv, capture_output=True, text=True)
        if proc.returncode != 0:
            raise RuntimeError(f"{' '.join(argv)} failed:\n{proc.stderr[-2000:]}")

    def _user(self) -> list[str]:
        return ["--user", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp/home"]

    def run_agent(self, task: Task, argv: list[str], workspace: Path, env: dict[str, str], timeout: int) -> Completed:
        image = self._image(task, agents=True)
        env_flags = [flag for key in env for flag in ("-e", key)]
        cmd = [self.docker, "run", "--rm", *self._user(), *env_flags,
               "-v", f"{workspace.resolve()}:/work", "-w", "/work", image, *argv]
        return _run(cmd, cwd=None, env={**os.environ, **env}, timeout=timeout)

    def run_grader(self, task: Task, workspace: Path, out_dir: Path, timeout: int) -> Completed:
        image = self._image(task, agents=False)
        out_dir.mkdir(parents=True, exist_ok=True)
        cmd = [self.docker, "run", "--rm", "--network", "none", *self._user(),
               "-v", f"{workspace.resolve()}:/work",
               "-v", f"{task.hidden.resolve()}:/hidden:ro",
               "-v", f"{out_dir.resolve()}:/out",
               image, "bash", f"/hidden/{task.grade_script.name}", "/work", "/hidden", "/out"]
        return _run(cmd, cwd=None, env=None, timeout=timeout)


def make_backend(name: str):
    if name == "local":
        return LocalBackend()
    if name == "docker":
        return DockerBackend()
    raise SystemExit(f"unknown backend {name!r} (local or docker)")
