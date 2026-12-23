"""Command line: python -m harness <command> ...

  list                                  tasks and their checks
  validate [TASK ...] [--runs N]        grader QA (reference passes, starter and mutants fail)
  run TASK --agent AGENT [--trials N]   run an agent and grade each trial
  report RUN_DIR                        summarize a run directory
  rubric TRIAL_DIR ... [--runs N]       LLM rubric grading of finished trials (needs CLAUDE_CODE_OAUTH_TOKEN or ANTHROPIC_API_KEY)
  rubric-qa [TASK ...] [--runs N]       rubric QA: the judge scores the reference high and mutants low
"""
from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

from . import rubric
from .agents import make_agent
from .backends import make_backend
from .report import print_summary, summarize
from .run import run_trials
from .task import REPO_ROOT, all_tasks, find
from .validate import validate


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="python -m harness", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("list", help="list tasks")

    p = sub.add_parser("validate", help="check that graders pass the reference and fail mutants")
    p.add_argument("tasks", nargs="*", help="task ids (default: all)")
    p.add_argument("--runs", type=int, default=3, help="runs of the reference and of each mutant")
    p.add_argument("--jobs", type=int, default=1, help="trials to run at once")
    p.add_argument("--backend", default="local", choices=["local", "docker"])
    p.add_argument("--keep", type=Path, help="keep trial folders here")

    p = sub.add_parser("run", help="run an agent on a task")
    p.add_argument("task")
    p.add_argument("--agent", required=True,
                   help="claude-code, codex, reference, noop or mutant:<name>")
    p.add_argument("--trials", type=int, default=1)
    p.add_argument("--model")
    p.add_argument("--max-budget-usd", type=float, help="per trial, Claude Code only")
    p.add_argument("--backend", default="docker", choices=["local", "docker"])
    p.add_argument("--allow-host-agents", action="store_true",
                   help="let coding agents run directly on this machine (only on a disposable machine)")
    p.add_argument("--runs-dir", type=Path, default=REPO_ROOT / "runs")

    p = sub.add_parser("report", help="summarize a run directory")
    p.add_argument("run_dir", type=Path)

    for cmd, helptext in (("rubric", "LLM rubric grading of trial folders"),
                          ("rubric-qa", "check the rubric judge on the reference and mutants")):
        p = sub.add_parser(cmd, help=helptext)
        if cmd == "rubric":
            p.add_argument("trials", nargs="+", type=Path,
                           help="trial folders (with result.json), or run folders holding trial-*/")
        else:
            p.add_argument("tasks", nargs="*", help="task ids (default: every task with rubric_qa/)")
            p.add_argument("--keep", type=Path, help="write each judgment here as JSON")
        p.add_argument("--runs", type=int, default=rubric.DEFAULT_RUNS, help="judgments per trial")
        p.add_argument("--model", default=os.environ.get("RUBRIC_MODEL", rubric.DEFAULT_MODEL),
                       help="judge model (default: $RUBRIC_MODEL or %(default)s)")
        p.add_argument("--effort", choices=["low", "medium", "high", "xhigh", "max"],
                       help="judge effort (default: the model's own)")

    args = parser.parse_args(argv)

    if args.command == "list":
        for task in all_tasks():
            print(f"{task.id}: {task.title}")
            print(f"  {len(task.checks)} checks, {len(task.mutants())} mutants, "
                  f"{task.time_limit_minutes} min limit")
        return 0

    if args.command == "validate":
        tasks = [find(t) for t in args.tasks] if args.tasks else all_tasks()
        backend = make_backend(args.backend)
        results = [validate(t, backend, args.runs, args.keep / t.id if args.keep else None, args.jobs) for t in tasks]
        return 0 if all(results) else 1

    if args.command == "run":
        task = find(args.task)
        agent = make_agent(args.agent, args.model, args.max_budget_usd)
        backend = make_backend(args.backend)
        print(f"{task.id}: {args.trials} trial(s) of {agent.name} on {args.backend}")
        run_dir = run_trials(task, agent, backend, args.trials, args.runs_dir, args.allow_host_agents)
        print_summary(summarize(run_dir))
        print(f"artifacts: {run_dir}")
        return 0

    if args.command == "rubric":
        judge = rubric.make_judge()
        dirs = []
        for d in args.trials:
            dirs += [d] if (d / "result.json").is_file() else sorted(d.glob("trial-*"))
        failed = 0
        for d in dirs:
            try:
                rubric.print_result(str(d), rubric.judge_trial(d, judge, args.model, args.runs, args.effort))
            except rubric.JudgeError as e:  # keep the judgments of the other trials
                print(f"  {d}: NOT JUDGED: {e}")
                failed += 1
        return 1 if failed or not dirs else 0

    if args.command == "rubric-qa":
        tasks = ([find(t) for t in args.tasks] if args.tasks
                 else [t for t in all_tasks() if (t.root / "rubric_qa").is_dir()])
        judge = rubric.make_judge()
        results = [rubric.rubric_qa(t, judge, args.model, args.runs, args.effort,
                                    args.keep / t.id if args.keep else None) for t in tasks]
        return 0 if all(results) else 1

    if args.command == "report":
        print_summary(summarize(args.run_dir))
        return 0
    return 2


if __name__ == "__main__":
    sys.exit(main())
