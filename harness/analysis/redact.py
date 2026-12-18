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
# A pattern may have a group named "keep": that text stays, the rest is replaced.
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
    ("basic_auth", re.compile(
        r"(?i)(?P<keep>authorization[\"']?\s*[:=]\s*[\"']?basic\s+)[A-Za-z0-9+/]{8,}={0,2}")),
    ("url_credentials", re.compile(r"(?<=://)[^/\s:@]+:[^/\s@]+(?=@)")),
]

# The part of a name that says it holds a secret (API_KEY, api-key, x-api-key,
# auth_token, DB_PASSWORD, ...). "tokens" and "tokenizer" are not secrets:
# token counts such as input_tokens must stay readable.
_SECRET_WORD = r"(?:API[_\-]?KEY|TOKEN(?![A-Za-z])|SECRET|PASSWORD|PASSWD|CREDENTIALS?)"
_SECRET_KEY = re.compile(r"(?i)" + _SECRET_WORD)

# NAME=value, NAME: value, "name": "value", x-api-key: value. A quoted value
# runs to its closing quote (spaces included); an unquoted one to whitespace or
# a quote, so commas and semicolons inside a password are covered.
_ASSIGNMENT = re.compile(
    r"""(?ix)
    (?<![A-Za-z0-9_\-])
    (?P<name>[A-Z0-9_\-]*""" + _SECRET_WORD + r"""[A-Z0-9_\-]*)
    (?:
        (?P<qsep>["']?\s*[:=]\s*)(?P<q>["'])(?P<qval>[^\n]*?)(?P=q)
      | (?P<sep>["']?\s*[:=]\s*)(?P<value>[^\s"']+)
    )
    """)


def _has_letter(value: str) -> bool:
    return any(c.isalpha() for c in value)


def redact(text: str) -> tuple[str, int]:
    """Return text with secrets replaced by [REDACTED:<kind>], and how many were replaced."""
    if not text:
        return text, 0
    count = 0
    for kind, pattern in _PATTERNS:
        mark = MARK.format(kind=kind)
        if "keep" in pattern.groupindex:
            text, n = pattern.subn(lambda m, mark=mark: m.group("keep") + mark, text)
        else:
            text, n = pattern.subn(mark, text)
        count += n

    def _assign(m: re.Match[str]) -> str:
        nonlocal count
        mark = MARK.format(kind="assignment")
        if m.group("q") is not None:
            value = m.group("qval")
            if value.startswith("[REDACTED:") or len(value) < 4 or not _has_letter(value):
                return m.group(0)
            count += 1
            return f"{m.group('name')}{m.group('qsep')}{m.group('q')}{mark}{m.group('q')}"
        value = m.group("value")
        if value.startswith("[REDACTED:") or len(value) < 6 or not _has_letter(value):
            return m.group(0)
        count += 1
        return f"{m.group('name')}{m.group('sep')}{mark}"

    text = _ASSIGNMENT.sub(_assign, text)
    return text, count


def is_secret_key(key: str) -> bool:
    """True when a mapping key names a secret (api_key, X-Api-Key, auth_token, PASSWORD)."""
    return bool(_SECRET_KEY.search(key))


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
        """Redact a nested JSON value. Every string under a key that names a
        secret is replaced whole, at any depth (tool inputs, config, requests)."""
        if isinstance(obj, str):
            return self.text(obj, limit)
        if isinstance(obj, list):
            return [self.value(v, limit) for v in obj]
        if isinstance(obj, dict):
            out = {}
            for k, v in obj.items():
                key = self.text(str(k))
                out[key] = self._secret(v) if is_secret_key(str(k)) else self.value(v, limit)
            return out
        return obj

    def _secret(self, obj):
        """Replace every non-empty string in obj; numbers, booleans and null stay."""
        if isinstance(obj, str):
            if not obj or obj.startswith("[REDACTED:"):
                return obj
            self.count += 1
            return MARK.format(kind="key")
        if isinstance(obj, list):
            return [self._secret(v) for v in obj]
        if isinstance(obj, dict):
            return {self.text(str(k)): self._secret(v) for k, v in obj.items()}
        return obj
