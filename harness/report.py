"""Summaries of a run directory: pass rate, mean score and which checks failed how often."""
from __future__ import annotations

import json
from collections import Counter
from pathlib import Path


def summarize(run_dir: Path) -> dict:
    records = [json.loads(p.read_text()) for p in sorted(run_dir.glob("trial-*/result.json"))]
    if not records:
        raise SystemExit(f"no trials in {run_dir}")
    failures: Counter[str] = Counter()
    for r in records:
        failures.update(c["name"] for c in r["grade"]["checks"] if not c["passed"])
    passes = sum(r["grade"]["passed"] for r in records)
    summary = {
        "task": records[0]["task"],
        "agent": records[0]["agent"],
        "trials": len(records),
        "passes": passes,
        "pass_rate": round(passes / len(records), 3),
        "mean_score": round(sum(r["grade"]["score"] for r in records) / len(records), 3),
        "check_failures": dict(failures.most_common()),
    }
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2))
    return summary


def print_summary(summary: dict) -> None:
    print(f"{summary['task']} / {summary['agent']}: {summary['passes']}/{summary['trials']} passed "
          f"(mean score {summary['mean_score']:.2f})")
    for name, n in summary["check_failures"].items():
        print(f"  {name}: failed in {n} of {summary['trials']} trials")
