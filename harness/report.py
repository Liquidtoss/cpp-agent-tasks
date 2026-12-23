"""Summaries of a run directory: pass rate, mean score and which checks failed how often."""
from __future__ import annotations

import json
import shutil
from collections import Counter
from pathlib import Path


def trial_label(agent: str, model: str | None) -> str:
    """Folder name for one agent and model, such as claude-code-claude-opus-5-5."""
    label = agent.replace(":", "-")
    return f"{label}-{model}" if model else label


def merge_trials(src: Path, dest: Path) -> int:
    """Copy every trial found under src to dest/<task>/<agent-model>/trial-NN.

    Each trial's place comes from its own result.json, not from where it was found,
    and a trial that would land on another one is refused, so two models never mix.
    """
    count = 0
    for result in sorted(src.rglob("trial-*/result.json")):
        record = json.loads(result.read_text())
        label = trial_label(record["agent"], record.get("requested_model"))
        target = dest / record["task"] / label / result.parent.name
        if target.exists():
            raise SystemExit(f"two trials would both be {target.relative_to(dest)}")
        shutil.copytree(result.parent, target)
        count += 1
    if not count:
        raise SystemExit(f"no trials under {src}")
    return count


def summarize(run_dir: Path) -> dict:
    records = [json.loads(p.read_text()) for p in sorted(run_dir.glob("trial-*/result.json"))]
    if not records:
        raise SystemExit(f"no trials in {run_dir}")
    failures: Counter[str] = Counter()
    for r in records:
        failures.update(c["name"] for c in r["grade"]["checks"] if not c["passed"])
    passes = sum(r["grade"]["passed"] for r in records)
    runs = [r.get("agent_run", {}) for r in records]
    costs = [a["cost_usd"] for a in runs if a.get("cost_usd") is not None]
    turns = [a["turns"] for a in runs if a.get("turns") is not None]
    summary = {
        "task": records[0]["task"],
        "agent": records[0]["agent"],
        "model": records[0].get("requested_model") or runs[0].get("model"),
        "models_reported": sorted({a["model"] for a in runs if a.get("model")}),
        "agent_versions": sorted({a["agent_version"] for a in runs if a.get("agent_version")}),
        "trials": len(records),
        "passes": passes,
        "pass_rate": round(passes / len(records), 3),
        "mean_score": round(sum(r["grade"]["score"] for r in records) / len(records), 3),
        "mean_seconds": round(sum(a.get("seconds", 0) for a in runs) / len(records), 1),
        "mean_turns": round(sum(turns) / len(turns), 1) if turns else None,
        "total_cost_usd": round(sum(costs), 2) if costs else None,
        "check_failures": dict(failures.most_common()),
    }
    rubrics = [json.loads(p.read_text()) for p in sorted(run_dir.glob("trial-*/rubric.json"))]
    if rubrics:
        summary["rubric"] = {
            "trials_judged": len(rubrics),
            "judge_models": sorted({r["model"] for r in rubrics}),
            "mean_rubric_score": round(sum(r["rubric_score"] for r in rubrics) / len(rubrics), 3),
            "mean_combined_score": round(sum(r["combined_score"] for r in rubrics) / len(rubrics), 3),
            "rubric_weight": rubrics[0]["rubric_weight"],
            "trials_with_disagreement": sum(bool(r["flagged"]) for r in rubrics),
        }
    (run_dir / "summary.json").write_text(json.dumps(summary, indent=2))
    return summary


def print_summary(summary: dict) -> None:
    model = f" ({summary['model']})" if summary.get("model") else ""
    print(f"{summary['task']} / {summary['agent']}{model}: {summary['passes']}/{summary['trials']} passed "
          f"(mean score {summary['mean_score']:.2f})")
    if "rubric" in summary:
        r = summary["rubric"]
        print(f"  rubric ({r['trials_judged']} trials judged): mean {r['mean_rubric_score']:.2f}, "
              f"combined {r['mean_combined_score']:.3f} (rubric weight {r['rubric_weight']})")
    for name, n in summary["check_failures"].items():
        print(f"  {name}: failed in {n} of {summary['trials']} trials")
