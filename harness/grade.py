"""Grading: run the task's hidden grader on a finished workspace and score it."""
from __future__ import annotations

import hashlib
import shutil
from dataclasses import asdict, dataclass, field
from pathlib import Path

from .task import Task


@dataclass
class CheckResult:
    name: str
    passed: bool
    detail: str = ""


@dataclass
class GradeResult:
    passed: bool
    score: float
    checks: list[CheckResult]
    seconds: float
    grader_timed_out: bool = False
    unexpected_checks: list[str] = field(default_factory=list)

    def failed(self) -> list[CheckResult]:
        return [c for c in self.checks if not c.passed]

    def to_dict(self) -> dict:
        return asdict(self)


def parse_check_lines(text: str) -> dict[str, CheckResult]:
    """Parse "CHECK <name> PASS" and "CHECK <name> FAIL <detail>" lines; ignore anything else."""
    results: dict[str, CheckResult] = {}
    for line in text.splitlines():
        parts = line.strip().split(" ", 3)
        if len(parts) < 3 or parts[0] != "CHECK" or parts[2] not in ("PASS", "FAIL"):
            continue
        name, verdict = parts[1], parts[2]
        detail = parts[3] if len(parts) > 3 else ""
        results[name] = CheckResult(name, verdict == "PASS", detail)
    return results


def _sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def protected_files_check(task: Task, workspace: Path) -> CheckResult:
    """Files the agent must not change must match the originals byte for byte."""
    changed = []
    for rel in task.protected:
        mine, original = workspace / rel, task.workspace / rel
        if not mine.is_file():
            changed.append(f"{rel} (deleted)")
        elif _sha256(mine) != _sha256(original):
            changed.append(rel)
    if changed:
        return CheckResult("protected_files", False, "changed: " + ", ".join(changed))
    return CheckResult("protected_files", True)


def grade(task: Task, workspace: Path, backend, scratch: Path) -> GradeResult:
    """Grade a copy of `workspace`, so grading can't change the agent's result.

    A modified protected file scores 0: it usually means the agent edited code
    or tests it was told not to touch.
    """
    if scratch.exists():
        shutil.rmtree(scratch)
    copy = scratch / "workspace"
    shutil.copytree(workspace, copy, ignore=shutil.ignore_patterns(".git"))

    protected = protected_files_check(task, copy)
    run = backend.run_grader(task, copy, scratch / "out", timeout=task.grade_timeout)
    (scratch / "grader.stdout").write_text(run.stdout)
    (scratch / "grader.stderr").write_text(run.stderr)

    reported = parse_check_lines(run.stdout)
    checks = [protected]
    for name in task.checks:
        if name == "protected_files":
            continue
        if name in reported:
            checks.append(reported[name])
        else:
            why = "grader timed out" if run.timed_out else "not reported by the grader"
            checks.append(CheckResult(name, False, why))
    unexpected = sorted(set(reported) - set(task.checks))

    passed_count = sum(c.passed for c in checks)
    score = 0.0 if not protected.passed else passed_count / len(checks)
    return GradeResult(
        passed=all(c.passed for c in checks) and not unexpected,
        score=round(score, 4),
        checks=checks,
        seconds=round(run.seconds, 1),
        grader_timed_out=run.timed_out,
        unexpected_checks=unexpected,
    )
