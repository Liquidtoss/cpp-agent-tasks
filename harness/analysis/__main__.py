"""Command line: python -m harness.analysis <command> ...

  ingest SRC [SRC ...] [--out DIR] [--source NAME] [--overwrite]
      Read trial folders under each SRC (a published run-results folder, a local
      run folder or one trial folder) without changing them, and write
      trials.jsonl, events.jsonl and ingest-report.json to DIR (default
      runs/analysis/ingest, git-ignored). Secrets are redacted before writing.
"""
from __future__ import annotations

import argparse
import json
import os
import sys
import tempfile
from pathlib import Path

from ..task import REPO_ROOT
from .ingest import ingest

OUTPUTS = ("trials.jsonl", "events.jsonl", "ingest-report.json")


def _inside(path: Path, root: Path) -> bool:
    path, root = path.resolve(), root.resolve()
    return path == root or root in path.parents


def _write(path: Path, text: str) -> None:
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=f".{path.name}.")
    with os.fdopen(fd, "w") as f:
        f.write(text)
    os.replace(tmp, path)


def write_outputs(result: dict, out: Path, overwrite: bool = False) -> None:
    out.mkdir(parents=True, exist_ok=True)
    existing = [n for n in OUTPUTS if (out / n).exists()]
    if existing and not overwrite:
        raise SystemExit(f"{out} already holds {', '.join(existing)}; pass --overwrite or pick another --out")
    _write(out / "trials.jsonl", "".join(json.dumps(t, sort_keys=True) + "\n" for t in result["trials"]))
    _write(out / "events.jsonl", "".join(json.dumps(e, sort_keys=True) + "\n" for e in result["events"]))
    _write(out / "ingest-report.json", json.dumps(result["report"], indent=2, sort_keys=True) + "\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="python -m harness.analysis", description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("ingest", help="normalise trial folders into JSONL records")
    p.add_argument("sources", nargs="+", type=Path)
    p.add_argument("--out", type=Path, default=REPO_ROOT / "runs" / "analysis" / "ingest")
    p.add_argument("--source", help="trial_id source name (one SRC only); default from the folder name")
    p.add_argument("--overwrite", action="store_true", help="replace earlier outputs in --out")
    args = parser.parse_args(argv)

    if args.command == "ingest":
        if args.source and len(args.sources) != 1:
            parser.error("--source needs exactly one SRC")
        for src in args.sources:
            if _inside(args.out, src):
                parser.error(f"--out {args.out} is inside {src}; inputs are never written to")
        result = ingest(args.sources, [args.source] if args.source else None)
        write_outputs(result, args.out, args.overwrite)
        rep = result["report"]
        print(f"{rep['trials']} trials ({rep['real_trials']} real, {rep['synthetic_trials']} synthetic), "
              f"{rep['events']} events, {rep['redactions']} redactions, "
              f"{len(rep['skipped'])} skipped -> {args.out}")
        return 0
    return 2


if __name__ == "__main__":
    sys.exit(main())
