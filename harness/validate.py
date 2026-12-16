"""Grader QA. A task is ready only if its grader is fair and catches real mistakes:

- the reference solution passes every check, on every repeated run (determinism);
- the untouched starter fails;
- every mutant (the reference with one deliberate mistake) fails, on every run.
"""
from __future__ import annotations

import tempfile
from pathlib import Path

from .agents import MutantAgent, NoopAgent, ReferenceAgent
from .run import run_trial
from .task import Task, layout_problems


def validate(task: Task, backend, runs: int, keep: Path | None = None) -> bool:
    print(f"== {task.id}")
    ok = True
    for problem in layout_problems(task):
        print(f"  LAYOUT {problem}")
        ok = False

    base = keep or Path(tempfile.mkdtemp(prefix=f"validate-{task.id}-"))

    def trials(agent, n: int) -> list[dict]:
        return [run_trial(task, agent, backend, base / agent.name.replace(":", "-") / f"run-{i}")["grade"]
                for i in range(1, n + 1)]

    for i, g in enumerate(trials(ReferenceAgent(), runs), 1):
        if g["passed"]:
            print(f"  ok    reference run {i}: all {len(g['checks'])} checks pass")
        else:
            ok = False
            failed = "; ".join(f"{c['name']}: {c['detail']}" for c in g["checks"] if not c["passed"])
            print(f"  BAD   reference run {i} failed: {failed or 'unexpected checks ' + str(g['unexpected_checks'])}")

    for agent, n in [(NoopAgent(), 1)] + [(MutantAgent(m), runs) for m in task.mutants()]:
        for i, g in enumerate(trials(agent, n), 1):
            caught = [c["name"] for c in g["checks"] if not c["passed"]]
            if g["passed"]:
                ok = False
                print(f"  BAD   {agent.name} run {i} passed: the grader doesn't catch this mistake")
            else:
                print(f"  ok    {agent.name} run {i}: caught by {', '.join(caught)}")
    print(f"== {task.id}: {'VALID' if ok else 'NOT VALID'}" + (f" (artifacts in {base})" if keep else ""))
    return ok
