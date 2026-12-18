"""Secret redaction for everything ingestion stores or reports.

Agent transcripts, diffs and final messages are untrusted and may echo
credentials (an environment dump, a token pasted into a command). Every string
ingestion keeps passes through redact() first. Redaction is one-way: the
original text is never written anywhere by the analysis code.
"""
from __future__ import annotations

import re

MARK = "[REDACTED:{kind}]"

# Order matters: the specific token shapes go before the generic assignments.
_PATTERNS: list[tuple[str, re.Pattern[str]]] = [
    ("private_key", re.compile(
        r"-----BEGIN [A-Z ]*PRIVATE KEY-----.*?(?:-----END [A-Z ]*PRIVATE KEY-----|\Z)", re.S)),
    ("anthropic_key", re.compile(r"sk-ant-[A-Za-z0-9_\-]{8,}")),
    ("openai_key", re.compile(r"sk-(?:proj-|svcacct-|admin-)?[A-Za-z0-9_\-]{20,}")),
    ("github_token", re.compile(r"(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{20,})")),
    ("aws_access_key", re.compile(r"\b(?:AKIA|ASIA)[0-9A-Z]{16}\b")),
    ("slack_token", re.compile(r"xox[abpors]-[A-Za-z0-9\-]{10,}")),
    ("google_api_key", re.compile(r"AIza[0-9A-Za-z_\-]{35}")),
    ("jwt", re.compile(r"\beyJ[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}\.[A-Za-z0-9_\-]{8,}")),
    ("bearer", re.compile(r"(?i)(?<=bearer )[A-Za-z0-9._~+/\-]{16,}=*")),
    ("url_credentials", re.compile(r"(?<=://)[^/\s:@]+:[^/\s@]+(?=@)")),
]

# NAME=value / "name": "value" where the name says it holds a secret.
_ASSIGNMENT = re.compile(
    r"""(?ix)
    (?P<name>\b[A-Z0-9_]*(?:API_?KEY|TOKEN|SECRET|PASSWORD|PASSWD|CREDENTIALS?)[A-Z0-9_]*)
    (?P<sep>["']?\s*[:=]\s*["']?)
    (?P<value>(?=[^\s"',;}]*[A-Za-z])[^\s"',;}]{6,})
    """)


def redact(text: str) -> tuple[str, int]:
    """Return text with secrets replaced by [REDACTED:<kind>], and how many were replaced."""
    if not text:
        return text, 0
    count = 0
    for kind, pattern in _PATTERNS:
        text, n = pattern.subn(MARK.format(kind=kind), text)
        count += n

    def _assign(m: re.Match[str]) -> str:
        nonlocal count
        if m.group("value").startswith("[REDACTED:"):
            return m.group(0)
        count += 1
        return f"{m.group('name')}{m.group('sep')}{MARK.format(kind='assignment')}"

    text = _ASSIGNMENT.sub(_assign, text)
    return text, count


class Redactor:
    """Redacts strings and nested JSON values, keeping a running count."""

    def __init__(self) -> None:
        self.count = 0

    def text(self, value: str | None, limit: int | None = None) -> str | None:
        if value is None:
            return None
        # Redact before cutting, so a secret is never split into an unmatched half.
        clean, n = redact(value)
        self.count += n
        if limit is not None and len(clean) > limit:
            clean = clean[:limit] + f"... [{len(clean) - limit} more characters]"
        return clean

    def value(self, obj, limit: int | None = None):
        if isinstance(obj, str):
            return self.text(obj, limit)
        if isinstance(obj, list):
            return [self.value(v, limit) for v in obj]
        if isinstance(obj, dict):
            return {self.text(str(k)): self.value(v, limit) for k, v in obj.items()}
        return obj
