"""Tasks live in tasks/<id>/ and are described by task.toml."""
from __future__ import annotations

import os
import tomllib
from dataclasses import dataclass
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
# HARNESS_TASKS_DIR runs the same commands on another set of tasks, such as a private one.
TASKS_DIR = Path(os.environ.get("HARNESS_TASKS_DIR") or REPO_ROOT / "tasks")

# Checks every task must declare: the harness runs the first, the grader must report the second.
REQUIRED_CHECKS = ("protected_files", "build")


@dataclass(frozen=True)
class Task:
    id: str
    title: str
    root: Path
    language: str
    time_limit_minutes: int
    summary: str
    difficulty: tuple[str, ...]
    protected: tuple[str, ...]
    grade_script: Path
    grade_timeout: int
    checks: dict[str, str]

    @property
    def workspace(self) -> Path:
        """The starter repository the agent works in."""
        return self.root / "workspace"

    @property
    def hidden(self) -> Path:
        """Hidden tests and the grading script; never shown to the agent."""
        return self.root / "hidden"

    @property
    def reference(self) -> Path:
        """Files that, copied over the workspace, make a correct solution."""
        return self.root / "reference"

    @property
    def dockerfile(self) -> Path:
        return self.root / "environment" / "Dockerfile"

    def prompt(self) -> str:
        return (self.root / "prompt.md").read_text()

    def mutants(self) -> list[str]:
        """Deliberately broken solutions (reference plus one mistake) the grader must fail."""
        d = self.root / "mutants"
        return sorted(p.name for p in d.iterdir() if p.is_dir()) if d.is_dir() else []

    @classmethod
    def load(cls, root: Path) -> "Task":
        root = root.resolve()
        data = tomllib.loads((root / "task.toml").read_text())
        grade = data.get("grade", {})
        task = cls(
            id=data["id"],
            title=data["title"],
            root=root,
            language=data.get("language", "cpp"),
            time_limit_minutes=int(data.get("time_limit_minutes", 45)),
            summary=data.get("summary", "").strip(),
            difficulty=tuple(data.get("difficulty", ())),
            protected=tuple(data.get("protected", ())),
            grade_script=root / grade.get("script", "hidden/grade.sh"),
            grade_timeout=int(grade.get("timeout_seconds", 900)),
            checks=dict(data.get("checks", {})),
        )
        if task.id != root.name:
            raise ValueError(f"{root}: task id {task.id!r} must match the folder name")
        return task


def all_tasks() -> list[Task]:
    return [Task.load(p) for p in sorted(TASKS_DIR.iterdir()) if (p / "task.toml").is_file()]


def find(name: str) -> Task:
    """A task by id, or by path to its folder."""
    path = Path(name)
    if (path / "task.toml").is_file():
        return Task.load(path)
    if (TASKS_DIR / name / "task.toml").is_file():
        return Task.load(TASKS_DIR / name)
    known = ", ".join(t.id for t in all_tasks()) or "none"
    raise SystemExit(f"unknown task {name!r} (known: {known})")


def layout_problems(task: Task) -> list[str]:
    """Structural problems that would make a task unfair or ungradeable."""
    problems = []
    for rel in ("prompt.md", "workspace", "hidden", "reference", "environment/Dockerfile"):
        if not (task.root / rel).exists():
            problems.append(f"missing {rel}")
    if not task.grade_script.is_file():
        problems.append(f"missing grade script {task.grade_script.relative_to(task.root)}")
    for name in REQUIRED_CHECKS:
        if name not in task.checks:
            problems.append(f"task.toml must declare the {name!r} check")
    for rel in task.protected:
        if not (task.workspace / rel).is_file():
            problems.append(f"protected file {rel} is not in the workspace")
    if task.hidden.is_dir() and task.workspace.is_dir():
        hidden_names = {p.name for p in task.hidden.rglob("*") if p.is_file()}
        leaked = sorted(p.name for p in task.workspace.rglob("*") if p.is_file() and p.name in hidden_names)
        if leaked:
            problems.append(f"hidden files also appear in the workspace: {', '.join(leaked)}")
    if not task.mutants():
        problems.append("no mutants: add broken solutions the grader must fail")
    return problems
