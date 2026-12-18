"""Ingestion: read finished trial folders and write normalised, redacted records.

Inputs (read-only, see docs/eval-map.md "Smallest integration design"):
result.json, transcript.jsonl, final_message.md, changes.diff, workspace/ (optional)
and grade/grader.stdout of each trial, plus run-request.toml at a published
folder's top for budgets. grade/workspace/ and grade/out/ are never read.

Outputs: one trial record per trial and one event record per transcript line,
written by the CLI to an output folder outside the inputs. Every record has
schema_version and synthetic. A value the inputs don't hold is null, with the
reason in <field>_missing_reason or in the record's "missing" map; nothing is guessed.
"""
from __future__ import annotations

import hashlib
import json
import re
import tomllib
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

from ..grade import parse_check_lines
from ..report import trial_label
from .redact import Redactor

SCHEMA_VERSION = 1
INGEST_VERSION = "1.0.0"

SYNTHETIC_MARKER = "SYNTHETIC"   # a file of this name at a source's top marks all its trials synthetic
FIXED_AGENTS = ("noop", "reference")  # and mutant:<name>: fixed solutions, never model runs
PUBLISHED_SOURCE = re.compile(r"^\d{8}-\d{6}-.+-(?:run\d+|[0-9a-f]{7})$")
SANITIZER_CHECK = re.compile(r"(?i)(tsan|asan|ubsan|msan|sanitiz)")
SANITIZER_REPORT = re.compile(
    r"(ThreadSanitizer|AddressSanitizer|UndefinedBehaviorSanitizer|LeakSanitizer|MemorySanitizer)"
    r"|(runtime error:)")
TEST_COMMAND = re.compile(r"\b(ctest|make\s+(?:-\S+\s+)*test|pytest|unittest|\./build/\S*test\S*)\b")
EXCERPT = 2000          # characters kept of a tool input or tool output
MAX_LINE = 4_000_000    # a longer transcript line is not parsed


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _read(path: Path) -> bytes | None:
    """Bytes of a regular file inside the trial; None if absent. Symlinks are refused."""
    if path.is_symlink():
        raise PermissionError(f"{path.name} is a symlink; not followed")
    if not path.is_file():
        return None
    return path.read_bytes()


def source_id(root: Path, given: str | None = None) -> str:
    """The <source> part of a trial_id: a published folder's full name, else local/<name>."""
    if given:
        return given
    name = root.resolve().name
    return name if PUBLISHED_SOURCE.match(name) else f"local/{name}"


def find_trials(root: Path) -> list[Path]:
    """Every trial-NN folder under root (with or without result.json), sorted."""
    root = root.resolve()
    found = set()
    if root.name.startswith("trial-") and root.is_dir():
        found.add(root)
    for path in root.rglob("trial-*"):
        if not path.is_dir() or path.is_symlink():
            continue
        rel = path.relative_to(root).parts
        if "workspace" in rel or "grade" in rel:   # never inside an agent or grader copy
            continue
        found.add(path)
    return sorted(found)


@dataclass
class _Ctx:
    trial_id: str
    red: Redactor
    errors: list[str] = field(default_factory=list)
    missing: dict[str, str] = field(default_factory=dict)

    def miss(self, name: str, reason: str) -> None:
        self.missing[name] = reason


# ---------------------------------------------------------------- transcripts

@dataclass
class TranscriptSummary:
    present: bool = False
    format: str | None = None
    sha256: str | None = None
    lines: int = 0
    events: int = 0
    malformed_lines: int = 0
    duplicate_events: int = 0
    truncated: bool = False
    truncated_reason: str | None = None
    session_id: str | None = None
    reported_model: str | None = None
    agent_version: str | None = None
    permission_mode: str | None = None
    available_tools: list[str] | None = None
    tool_calls: Counter = field(default_factory=Counter)
    tool_errors: int = 0
    unfinished_tool_calls: int = 0
    test_commands: int = 0
    final: dict | None = None          # the terminal event's fields we keep
    usage: dict | None = None
    rate_limit: dict | None = None
    rate_limited: bool = False
    api_errors: list[str] = field(default_factory=list)


def _detect_format(events: list[dict]) -> str | None:
    for e in events:
        t = e.get("type")
        if t in ("system", "assistant", "user", "result", "rate_limit_event"):
            return "claude-code-stream-json"
        if isinstance(t, str) and (t.startswith(("thread.", "turn.", "item.")) or t == "error"):
            return "codex-exec-json"
    return None


def _event_key(raw: str, e: dict) -> str:
    """Identity used to spot a repeated event: its uuid, a Codex item's id and phase, else the line."""
    if isinstance(e.get("uuid"), str):
        return "uuid:" + e["uuid"]
    item = e.get("item")
    if isinstance(item, dict) and isinstance(item.get("id"), str):
        return f"item:{e.get('type')}:{item['id']}"
    return "raw:" + _sha256(raw.encode())


def parse_transcript(data: bytes, ctx: _Ctx) -> tuple[TranscriptSummary, list[dict]]:
    s = TranscriptSummary(present=True, sha256=_sha256(data))
    text = data.decode("utf-8", errors="replace")
    raw_lines = text.split("\n")
    ends_cleanly = text.endswith("\n") or not text
    if raw_lines and raw_lines[-1] == "":
        raw_lines.pop()
    parsed: list[tuple[int, str, dict | None]] = []
    for n, raw in enumerate(raw_lines, start=1):
        if not raw.strip():
            continue
        e = None
        if len(raw) <= MAX_LINE:
            try:
                e = json.loads(raw)
            except json.JSONDecodeError:
                e = None
        if not isinstance(e, dict):
            e = None
        parsed.append((n, raw, e))
    s.lines = len(raw_lines)
    good = [e for _, _, e in parsed if e is not None]
    s.format = _detect_format(good)
    if parsed and parsed[-1][2] is None and not ends_cleanly:
        s.truncated, s.truncated_reason = True, "last_line_incomplete"

    seen: set[str] = set()
    events: list[dict] = []
    open_tools: dict[str, str] = {}
    for n, raw, e in parsed:
        rec = {"schema_version": SCHEMA_VERSION, "event_id": f"{ctx.trial_id}#{n}",
               "trial_id": ctx.trial_id, "line": n, "duplicate": False}
        if e is None:
            s.malformed_lines += 1
            rec.update(type="malformed", excerpt=ctx.red.text(raw, 200))
            events.append(rec)
            continue
        key = _event_key(raw, e)
        if key in seen:
            s.duplicate_events += 1
            rec["duplicate"] = True
        seen.add(key)
        s.events += 1
        rec["type"] = ctx.red.text(str(e.get("type"))) if e.get("type") is not None else None
        rec["subtype"] = ctx.red.text(str(e["subtype"])) if e.get("subtype") is not None else None
        if s.format == "codex-exec-json":
            _codex_event(e, rec, s, ctx, open_tools)
        else:
            _claude_event(e, rec, s, ctx, open_tools)
        events.append(rec)

    s.unfinished_tool_calls = len(open_tools)
    if not s.truncated and s.events and s.final is None:
        s.truncated, s.truncated_reason = True, "no_terminal_event"
    return s, events


def _count_tool(rec: dict, s: TranscriptSummary, name: str, command: str | None) -> None:
    if rec["duplicate"]:
        return
    s.tool_calls[name] += 1
    if command and TEST_COMMAND.search(command):
        s.test_commands += 1


def _claude_event(e: dict, rec: dict, s: TranscriptSummary, ctx: _Ctx, open_tools: dict) -> None:
    t = e.get("type")
    if isinstance(e.get("session_id"), str) and not s.session_id:
        s.session_id = ctx.red.text(e["session_id"])
    if t == "system" and e.get("subtype") == "init":
        s.reported_model = ctx.red.text(e.get("model")) if isinstance(e.get("model"), str) else None
        v = e.get("claude_code_version")
        s.agent_version = ctx.red.text(v) if isinstance(v, str) else None
        pm = e.get("permissionMode")
        s.permission_mode = ctx.red.text(pm) if isinstance(pm, str) else None
        if isinstance(e.get("tools"), list):
            s.available_tools = [ctx.red.text(str(x)) for x in e["tools"]]
    message = e.get("message") if isinstance(e.get("message"), dict) else {}
    content = message.get("content") if isinstance(message.get("content"), list) else []
    if t == "assistant":
        for block in content:
            if isinstance(block, dict) and block.get("type") == "tool_use":
                name = str(block.get("name"))
                inp = block.get("input") if isinstance(block.get("input"), dict) else {}
                command = inp.get("command") if isinstance(inp.get("command"), str) else None
                rec.update(tool_name=ctx.red.text(name), tool_use_id=ctx.red.text(str(block.get("id"))),
                           tool_input=ctx.red.value(inp, EXCERPT))
                if not rec["duplicate"]:
                    open_tools[str(block.get("id"))] = name
                _count_tool(rec, s, name, command)
    elif t == "user":
        for block in content:
            if isinstance(block, dict) and block.get("type") == "tool_result":
                tid = str(block.get("tool_use_id"))
                body = block.get("content")
                if isinstance(body, list):
                    body = "\n".join(str(b.get("text", "")) for b in body if isinstance(b, dict))
                is_error = bool(block.get("is_error"))
                rec.update(tool_use_id=ctx.red.text(tid), tool_name=ctx.red.text(open_tools.get(tid)),
                           is_error=is_error, tool_output=ctx.red.text(str(body or ""), EXCERPT))
                open_tools.pop(tid, None)
                if is_error and not rec["duplicate"]:
                    s.tool_errors += 1
    elif t == "rate_limit_event":
        info = e.get("rate_limit_info") if isinstance(e.get("rate_limit_info"), dict) else {}
        windows = info.get("unifiedWindows") if isinstance(info.get("unifiedWindows"), dict) else {}
        s.rate_limit = {
            name: {"utilization": w.get("utilization"), "resets_at": w.get("resetsAt"),
                   "status": ctx.red.text(str(w.get("status")))}
            for name, w in windows.items() if isinstance(w, dict)}
        if info.get("status") not in (None, "allowed"):
            s.rate_limited = True
        rec["status"] = ctx.red.text(str(info.get("status")))
    elif t == "result":
        s.final = {
            "subtype": e.get("subtype"), "is_error": e.get("is_error"),
            "terminal_reason": e.get("terminal_reason"), "stop_reason": e.get("stop_reason"),
            "num_turns": e.get("num_turns"), "total_cost_usd": e.get("total_cost_usd"),
            "duration_ms": e.get("duration_ms"), "duration_api_ms": e.get("duration_api_ms"),
            "api_error_status": e.get("api_error_status"),
            "permission_denials": len(e["permission_denials"])
            if isinstance(e.get("permission_denials"), list) else None,
        }
        s.final = ctx.red.value(s.final)
        u = e.get("usage") if isinstance(e.get("usage"), dict) else None
        if u:
            s.usage = {"input_tokens": u.get("input_tokens"), "output_tokens": u.get("output_tokens"),
                       "cache_read_input_tokens": u.get("cache_read_input_tokens"),
                       "cache_creation_input_tokens": u.get("cache_creation_input_tokens")}
        if e.get("api_error_status") is not None:
            s.api_errors.append(ctx.red.text(str(e["api_error_status"])))


def _codex_event(e: dict, rec: dict, s: TranscriptSummary, ctx: _Ctx, open_tools: dict) -> None:
    t = e.get("type")
    if t == "thread.started" and isinstance(e.get("thread_id"), str):
        s.session_id = ctx.red.text(e["thread_id"])
    item = e.get("item") if isinstance(e.get("item"), dict) else None
    if item is not None:
        kind = str(item.get("type"))
        iid = str(item.get("id"))
        rec.update(item_id=ctx.red.text(iid), item_type=ctx.red.text(kind))
        tool = kind if kind in ("command_execution", "file_change", "mcp_tool_call", "web_search") else None
        if tool:
            rec["tool_name"] = ctx.red.text(tool)
            command = item.get("command") if isinstance(item.get("command"), str) else None
            if command is not None:
                rec["tool_input"] = ctx.red.text(command, EXCERPT)
            if isinstance(item.get("changes"), list):
                rec["tool_input"] = ctx.red.value(item["changes"], EXCERPT)
            if t == "item.started" and not rec["duplicate"]:
                open_tools[iid] = tool
            if t == "item.completed":
                open_tools.pop(iid, None)
                _count_tool(rec, s, tool, command)
                if isinstance(item.get("aggregated_output"), str):
                    rec["tool_output"] = ctx.red.text(item["aggregated_output"], EXCERPT)
                failed = item.get("status") == "failed" or (
                    isinstance(item.get("exit_code"), int) and item["exit_code"] != 0)
                rec["is_error"] = failed
                if failed and not rec["duplicate"]:
                    s.tool_errors += 1
    if t == "turn.completed":
        u = e.get("usage") if isinstance(e.get("usage"), dict) else {}
        prev = s.usage or {"input_tokens": 0, "output_tokens": 0, "cache_read_input_tokens": 0,
                           "cache_creation_input_tokens": None}
        if not rec["duplicate"]:
            for ours, theirs in (("input_tokens", "input_tokens"), ("output_tokens", "output_tokens"),
                                 ("cache_read_input_tokens", "cached_input_tokens")):
                if isinstance(u.get(theirs), int):
                    prev[ours] = (prev[ours] or 0) + u[theirs]
        s.usage = prev
        s.final = {"subtype": "turn.completed", "is_error": False}
    elif t in ("turn.failed", "error"):
        err = e.get("error") if isinstance(e.get("error"), dict) else {}
        msg = err.get("message", e.get("message"))
        s.api_errors.append(ctx.red.text(str(msg), 300))
        rec["error"] = ctx.red.text(str(msg), 300)
        if t == "turn.failed":
            s.final = {"subtype": "turn.failed", "is_error": True}


# ---------------------------------------------------------------- diffs and grades

def parse_diff(data: bytes, red: Redactor) -> dict:
    """Files, line counts and a hash of changes.diff (git diff --stat -p)."""
    text = data.decode("utf-8", errors="replace")
    files: dict[str, dict] = {}
    current = None
    for line in text.splitlines():
        if line.startswith("diff --git "):
            m = re.match(r"diff --git a/(.*?) b/(.*)$", line)
            current = (m.group(2) if m else line[11:]).strip()
            files[current] = {"path": red.text(current), "added": 0, "removed": 0,
                              "new_file": False, "deleted_file": False, "binary": False}
        elif current is None:
            continue
        elif line.startswith("new file mode"):
            files[current]["new_file"] = True
        elif line.startswith("deleted file mode"):
            files[current]["deleted_file"] = True
        elif line.startswith("Binary files"):
            files[current]["binary"] = True
        elif line.startswith("+") and not line.startswith("+++"):
            files[current]["added"] += 1
        elif line.startswith("-") and not line.startswith("---"):
            files[current]["removed"] += 1
    redacted = red.text(text)
    return {"present": True, "sha256": _sha256(data), "bytes": len(data), "empty": not text.strip(),
            "files_changed": len(files), "insertions": sum(f["added"] for f in files.values()),
            "deletions": sum(f["removed"] for f in files.values()), "files": list(files.values()),
            "redacted_text_sha256": _sha256(redacted.encode())}


def grade_outcome(result: dict | None, grader_stdout: bytes | None, ctx: _Ctx) -> dict:
    """Checks from result.json, cross-checked with the CHECK lines in grade/grader.stdout."""
    g = result.get("grade") if isinstance(result, dict) and isinstance(result.get("grade"), dict) else None
    out = {"passed": None, "score": None, "checks": None, "failed_checks": None,
           "grader_seconds": None, "grader_timed_out": None, "unexpected_checks": None,
           "grader_stdout_present": grader_stdout is not None, "check_lines_disagree": None,
           "sanitizer": None}
    stdout_checks = None
    if grader_stdout is not None:
        text = grader_stdout.decode("utf-8", errors="replace")
        stdout_checks = {k: v.passed for k, v in parse_check_lines(text).items()}
        reports = Counter()
        for m in SANITIZER_REPORT.finditer(text):
            reports[m.group(1) or "UndefinedBehaviorSanitizer"] += 1
    else:
        ctx.miss("grader_stdout", "file_absent")
    checks = None
    if g is not None:
        out.update(passed=g.get("passed"), score=g.get("score"), grader_seconds=g.get("seconds"),
                   grader_timed_out=g.get("grader_timed_out"),
                   unexpected_checks=ctx.red.value(g.get("unexpected_checks")))
        if isinstance(g.get("checks"), list):
            checks = [{"name": ctx.red.text(str(c.get("name"))), "passed": bool(c.get("passed")),
                       "detail": ctx.red.text(str(c.get("detail") or ""), 500)}
                      for c in g["checks"] if isinstance(c, dict)]
    else:
        ctx.miss("grade", "result_json_absent_or_invalid")
    if checks is None and stdout_checks is not None:
        checks = [{"name": ctx.red.text(n), "passed": p, "detail": None} for n, p in sorted(stdout_checks.items())]
        ctx.errors.append("checks taken from grader.stdout: result.json has none")
    if checks is not None:
        out["checks"] = checks
        out["failed_checks"] = [c["name"] for c in checks if not c["passed"]]
        if stdout_checks is not None:
            # protected_files comes from the harness, not the grader, so it isn't in stdout.
            ours = {c["name"]: c["passed"] for c in checks if c["name"] in stdout_checks}
            out["check_lines_disagree"] = sorted(
                n for n in set(stdout_checks) | set(ours) if ours.get(n) != stdout_checks.get(n)
                and n in ours) or []
        san = [c for c in checks if SANITIZER_CHECK.search(c["name"])]
        out["sanitizer"] = {
            "checks": {c["name"]: c["passed"] for c in san},
            "passed": all(c["passed"] for c in san) if san else None,
            "reports_in_grader_stdout": dict(reports) if grader_stdout is not None else None,
        }
    return out


# ---------------------------------------------------------------- budgets

def load_request(root: Path, red: Redactor) -> tuple[dict | None, str | None]:
    """The run-request.toml at a published folder's top, if any: budgets and trial counts."""
    path = root / "run-request.toml"
    if path.is_symlink() or not path.is_file():
        return None, "run_request_not_in_source"
    try:
        data = tomllib.loads(path.read_text())
    except (tomllib.TOMLDecodeError, UnicodeDecodeError):
        return None, "run_request_unreadable"
    return red.value(data), None


def budget_for(request: dict | None, task: str | None, agent: str | None, model: str | None) -> dict:
    if request is None:
        return {"max_budget_usd": None, "max_total_usd": None, "trials_requested": None}
    runs = [r for r in request.get("run", []) if isinstance(r, dict)
            and r.get("task") == task and r.get("agent") == agent]
    with_model = [r for r in runs if r.get("model") == model] if model else []
    run = (with_model or runs or [None])[0] if len(with_model or runs) <= 1 else None
    return {"max_budget_usd": run.get("max_budget_usd") if run else None,
            "max_total_usd": request.get("max_total_usd"),
            "trials_requested": run.get("trials") if run else None,
            "request": request.get("request")}


# ---------------------------------------------------------------- one trial

def ingest_trial(trial: Path, source: str, root: Path, request: dict | None,
                 request_missing: str | None, marked_synthetic: bool = False) -> tuple[dict, list[dict]]:
    red = Redactor()
    rel = trial.relative_to(root.resolve()) if trial != root.resolve() else Path(trial.name)
    # Provisional id from the path; replaced from result.json below when it has task and agent.
    parts = rel.parts
    path_task = parts[-3] if len(parts) >= 3 else None
    path_label = parts[-2] if len(parts) >= 2 else None
    ctx = _Ctx(trial_id="", red=red)
    result = None
    try:
        raw = _read(trial / "result.json")
    except PermissionError as exc:
        raw = None
        ctx.errors.append(str(exc))
    if raw is None:
        ctx.miss("result_json", "file_absent")
    else:
        try:
            result = json.loads(raw.decode("utf-8", errors="replace"))
            if not isinstance(result, dict):
                raise ValueError("not an object")
        except (json.JSONDecodeError, ValueError) as exc:
            result = None
            ctx.errors.append(f"result.json unreadable: {red.text(str(exc), 200)}")
            ctx.miss("result_json", "unreadable")
    r = result or {}
    agent_run = r.get("agent_run") if isinstance(r.get("agent_run"), dict) else {}
    task = r.get("task") if isinstance(r.get("task"), str) else path_task
    agent = r.get("agent") if isinstance(r.get("agent"), str) else None
    requested_model = r.get("requested_model") if isinstance(r.get("requested_model"), str) else None
    label = trial_label(agent, requested_model) if agent else path_label
    if task is None:
        ctx.miss("task", "not_in_result_json_or_path")
    if label is None:
        ctx.miss("agent_label", "not_in_result_json_or_path")
    ctx.trial_id = red.text(f"{source}/{task or 'unknown-task'}/{label or 'unknown-agent'}/{trial.name}")

    synthetic = marked_synthetic or bool(r.get("synthetic")) or (agent is not None and (
        agent in FIXED_AGENTS or agent.startswith("mutant:")))

    files = {}
    for name in ("transcript.jsonl", "final_message.md", "changes.diff", "grade/grader.stdout"):
        try:
            files[name] = _read(trial / name)
        except PermissionError as exc:
            files[name] = None
            ctx.errors.append(str(exc))

    if files["transcript.jsonl"] is not None:
        ts, events = parse_transcript(files["transcript.jsonl"], ctx)
    else:
        ts, events = TranscriptSummary(), []
        ctx.miss("transcript", "not_a_coding_agent" if synthetic else "file_absent")

    diff = None
    if files["changes.diff"] is not None:
        diff = parse_diff(files["changes.diff"], red)
    else:
        ctx.miss("diff", "file_absent")

    workspace = trial / "workspace"
    if workspace.is_dir() and not workspace.is_symlink():
        ws, ws_reason = {"present": True}, None
    else:
        ws, ws_reason = None, "dropped_by_publish" if PUBLISHED_SOURCE.match(source) else "absent"

    final_message = None
    if files["final_message.md"] is not None:
        final_message = red.text(files["final_message.md"].decode("utf-8", errors="replace"), 20000)
    elif isinstance(agent_run.get("final_message"), str):
        final_message = red.text(agent_run["final_message"], 20000)
    else:
        ctx.miss("final_message", "file_absent")

    outcome = grade_outcome(result, files["grade/grader.stdout"], ctx)

    def reported(key):
        v = agent_run.get(key)
        return v if v not in ("", None) else None

    cost = reported("cost_usd")
    if cost is None and ts.final and isinstance(ts.final.get("total_cost_usd"), (int, float)):
        cost = ts.final["total_cost_usd"]
    if cost is None:
        ctx.miss("cost_usd", "not_reported_by_agent" if agent == "codex" or synthetic else "absent")
    reported_model = reported("model") or ts.reported_model
    if reported_model is None:
        ctx.miss("reported_model", "not_reported_by_agent")
    agent_version = reported("agent_version") or ts.agent_version
    if agent_version is None:
        ctx.miss("agent_version", "not_reported_by_agent")
    turns = reported("turns")
    if turns is None and ts.final:
        turns = ts.final.get("num_turns")

    budget = budget_for(request, task, agent, requested_model)
    if request is None:
        ctx.miss("budget", request_missing or "run_request_not_in_source")

    config = {"agent": agent, "requested_model": requested_model, "backend": r.get("backend"),
              "permission_mode": ts.permission_mode, "available_tools": ts.available_tools,
              "max_budget_usd": budget["max_budget_usd"]}
    config = red.value(config)
    config_id = _sha256(json.dumps(config, sort_keys=True).encode())[:12]

    timed_out = agent_run.get("timed_out") if isinstance(agent_run.get("timed_out"), bool) else None
    returncode = agent_run.get("returncode") if isinstance(agent_run.get("returncode"), int) else None
    final = ts.final or {}
    interruptions = {
        "agent_timed_out": timed_out,
        "agent_returncode": returncode,
        "result_subtype": final.get("subtype"),
        "is_error": final.get("is_error"),
        "terminal_reason": final.get("terminal_reason"),
        "transcript_truncated": ts.truncated if ts.present else None,
        "transcript_truncated_reason": ts.truncated_reason,
        "unfinished_tool_calls": ts.unfinished_tool_calls if ts.present else None,
        "permission_denials": final.get("permission_denials"),
        "rate_limited": ts.rate_limited if ts.present else None,
        "api_errors": ts.api_errors,
        "grader_timed_out": outcome["grader_timed_out"],
    }

    kind, kind_reason = classify(result is not None, outcome, interruptions, diff, synthetic)

    record = {
        "schema_version": SCHEMA_VERSION,
        "ingest_version": INGEST_VERSION,
        "synthetic": synthetic,
        "trial_id": ctx.trial_id,
        "source": red.text(source),
        "run_id": red.text(source),
        "source_path": red.text(str(rel)),
        "task": red.text(task),
        "agent": red.text(agent),
        "agent_label": red.text(label),
        "requested_model": red.text(requested_model),
        "reported_model": red.text(reported_model),
        "reported_fields_are_self_reported": ["reported_model", "agent_version", "cost_usd", "turns"],
        "agent_version": red.text(agent_version),
        "session_id": ts.session_id,
        "started": red.text(r.get("started")) if isinstance(r.get("started"), str) else None,
        "config": config,
        "config_id": config_id,
        "budget": red.value(budget),
        "outcome_kind": kind,
        "outcome_kind_reason": kind_reason,
        "outcome": outcome,
        "cost": {"cost_usd": cost, "cost_source": "agent_estimate" if cost is not None else None,
                 "tokens": ts.usage},
        "time": {"agent_seconds": reported("seconds"), "grader_seconds": outcome["grader_seconds"],
                 "duration_ms": final.get("duration_ms"), "duration_api_ms": final.get("duration_api_ms")},
        "turns": turns,
        "interruptions": interruptions,
        "rate_limit": ts.rate_limit,
        "tools": {"calls": dict(ts.tool_calls), "total_calls": sum(ts.tool_calls.values()),
                  "errors": ts.tool_errors, "test_commands": ts.test_commands,
                  "test_commands_method": "regex over shell commands (heuristic)"} if ts.present else None,
        "transcript": {"present": ts.present, "format": ts.format, "sha256": ts.sha256, "lines": ts.lines,
                       "events": ts.events, "malformed_lines": ts.malformed_lines,
                       "duplicate_events": ts.duplicate_events} if ts.present else None,
        "diff": diff,
        "workspace": ws,
        "workspace_missing_reason": ws_reason,
        "final_message": final_message,
        "missing": ctx.missing,
        "errors": ctx.errors,
        "redactions": red.count,
    }
    for e in events:
        e["synthetic"] = synthetic
    return record, events


def classify(have_result: bool, outcome: dict, intr: dict, diff: dict | None,
             synthetic: bool) -> tuple[str, str]:
    """passed, failed, infrastructure or unknown. Infrastructure is never an agent failure."""
    if not have_result:
        return "unknown", "result_json_missing_or_unreadable"
    if outcome.get("grader_timed_out"):
        return "infrastructure", "grader_timed_out"
    if intr.get("agent_returncode") == 97:
        return "infrastructure", "agent_login_failed"
    no_edit = diff is not None and diff["empty"]
    if intr.get("agent_timed_out") and no_edit:
        return "infrastructure", "agent_timed_out_before_any_edit"
    if outcome.get("passed") is True:
        return "passed", "all_checks_passed"
    if outcome.get("passed") is False:
        return "failed", "checks_failed"
    return "unknown", "no_grade"


# ---------------------------------------------------------------- many trials

def ingest(roots: list[Path], sources: list[str | None] | None = None) -> dict:
    """Ingest every trial under each root. Returns trials, events and a report; writes nothing."""
    trials: list[dict] = []
    events: list[dict] = []
    skipped: list[dict] = []
    seen_ids: dict[str, str] = {}
    seen_transcripts: dict[str, str] = {}
    sources = sources or [None] * len(roots)
    for root, given in zip(roots, sources):
        root = Path(root)
        if not root.is_dir():
            skipped.append({"path": Redactor().text(str(root)), "reason": "not_a_directory"})
            continue
        source = source_id(root, given)
        request, request_missing = load_request(root.resolve(), Redactor())
        marked = (root / SYNTHETIC_MARKER).is_file()
        for trial in find_trials(root):
            record, evs = ingest_trial(trial, source, root, request, request_missing, marked)
            tid = record["trial_id"]
            if tid in seen_ids:
                skipped.append({"trial_id": tid, "path": record["source_path"],
                                "reason": "duplicate_trial_id", "first_path": seen_ids[tid]})
                continue
            seen_ids[tid] = record["source_path"]
            sha = (record["transcript"] or {}).get("sha256")
            if sha and sha in seen_transcripts:
                record["duplicate_of"] = seen_transcripts[sha]
                record["errors"].append("transcript identical to another trial's")
            elif sha:
                seen_transcripts[sha] = tid
            trials.append(record)
            events.extend(evs)
    report = {
        "schema_version": SCHEMA_VERSION,
        "ingest_version": INGEST_VERSION,
        "trials": len(trials),
        "synthetic_trials": sum(t["synthetic"] for t in trials),
        # A trial without a readable result.json can't show it is a model run, so it isn't counted as one.
        "real_trials": sum(not t["synthetic"] and t["outcome_kind"] != "unknown" for t in trials),
        "unknown_provenance_trials": sum(not t["synthetic"] and t["outcome_kind"] == "unknown"
                                         for t in trials),
        "events": len(events),
        "outcome_kinds": dict(Counter(t["outcome_kind"] for t in trials)),
        "trials_with_errors": sum(bool(t["errors"]) for t in trials),
        "malformed_lines": sum((t["transcript"] or {}).get("malformed_lines", 0) for t in trials),
        "duplicate_events": sum((t["transcript"] or {}).get("duplicate_events", 0) for t in trials),
        "truncated_transcripts": sum(bool(t["interruptions"]["transcript_truncated"]) for t in trials),
        "redactions": sum(t["redactions"] for t in trials),
        "skipped": skipped,
    }
    return {"trials": trials, "events": events, "report": report}
