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
    # Authorization / Proxy-Authorization with any other scheme (token, Digest,
    # AWS4-HMAC-SHA256, a custom one): the scheme word stays, the credential
    # after it goes. It runs to whitespace, a quote or a comma, plus any further
    # comma-separated name=value or name="value" parameters (Digest, AWS SigV4).
    # Bearer and Basic have their own patterns above.
    ("authorization", re.compile(
        r"(?i)(?P<keep>(?<![A-Za-z0-9_])(?:proxy-)?authorization\\*[\"']?\s*[:=]\s*\\*[\"']?"
        r"(?!(?:bearer|basic)\b)[A-Za-z][A-Za-z0-9_.\-]*[ \t]+)"
        r"(?:[A-Za-z0-9_\-]+=(?:\\*\"[^\"\n\\]*\\*\"|[^\s\"',;\\]*)|[^\s\"',;\\]+)"
        r"(?:[ \t]*,[ \t]*(?:[A-Za-z0-9_\-]+=(?:\\*\"[^\"\n\\]*\\*\"|[^\s\"',;\\]*)"
        r"|[^\s\"',;\\]+))*")),
    ("url_credentials", re.compile(r"(?<=://)[^/\s:@]+:[^/\s@]+(?=@)")),
    ("stripe_key", re.compile(r"\b(?:sk|rk)_(?:live|test)_[A-Za-z0-9]{10,}")),
    ("gitlab_token", re.compile(r"\bglpat-[A-Za-z0-9_\-]{20,}")),
    ("huggingface_token", re.compile(r"\bhf_[A-Za-z0-9]{30,}")),
    ("npm_token", re.compile(r"\bnpm_[A-Za-z0-9]{36,}")),
    # curl -u user:password, curl --user=user:password: only after curl, and only
    # a value with a colon, so other -u flags (sort -u, git push -u) stay.
    ("cli_password", re.compile(
        r"(?P<keep>\bcurl\b[^\n|;&]*?\s(?:-u|--user)(?:[ \t]+|=)?)"
        r"(?P<qq>[\"']?)[^\s:\"']*:[^\s\"']+(?P=qq)")),
    # mysql -p<password>, sshpass -p<password>: only after these commands, since
    # -p<word> is otherwise common harmless text (g++ -pthread).
    ("cli_password", re.compile(
        r"(?P<keep>\b(?:mysql|mysqldump|mysqladmin|mariadb|sshpass)\b[^\n|;&]*?\s-p)[^\s\-][^\s]*")),
]

# The part of a name that says it holds a secret (API_KEY, api-key, x-api-key,
# auth_token, DB_PASSWORD, PRIVATE_KEY, Set-Cookie, ...). "tokens" and
# "tokenizer" are not secrets: token counts such as input_tokens must stay
# readable. A *_KEY name is a secret only with a prefix that says so, so
# primary_key, sort_key and cache_key stay readable. PASS and PWD count only
# after "_" or "-" (DB_PASS, MYSQL_PWD), so test output "PASS: ..." and the
# working-directory variable PWD=/home/user stay readable.
_KEY_PREFIX = (r"(?:API|PRIVATE|ENCRYPTION|SIGNING|SSH|ACCESS|SECRET|MASTER|CLIENT|AUTH|"
               r"SESSION|DEPLOY|HMAC|GPG|PGP|AES|CRYPTO|ENC|LICENSE)")
_SECRET_WORD = (r"(?:" + _KEY_PREFIX + r"[_\-]?KEYS?(?![A-Za-z])|TOKEN(?![A-Za-z])|SECRET|"
                r"PASSWORD|PASSWD|PASSPHRASE|(?<=[_\-])(?:PASS|PWD)(?![A-Za-z])|"
                r"COOKIES?(?![A-Za-z])|CREDENTIALS?|(?<![A-Za-z])PIN(?![A-Za-z]))")
_SECRET_KEY = re.compile(r"(?i)" + _SECRET_WORD)

# NAME=value, NAME: value, "name": "value", x-api-key: value, and the same
# with backslash-escaped quotes (NAME=\"value\", \"name\": \"value\") as they
# appear in raw or truncated JSON lines and JSON-in-JSON tool output.
#  - a quoted value runs to its matching closing quote (spaces and escaped
#    quotes included); a quote that never closes on the line is redacted to the
#    end of the line, so a truncated line cannot leak its tail;
#  - an unquoted value after "=" or after a quoted JSON key runs to whitespace
#    or a quote, so commas and semicolons inside a password are covered;
#  - an unquoted value after a bare "NAME:" (YAML, headers, env listings) runs
#    to the end of the line, so a password with spaces is covered.
_ASSIGNMENT = re.compile(
    r"""(?ix)
    (?<![A-Za-z0-9_\-])
    (?P<name>[A-Z0-9_\-]*""" + _SECRET_WORD + r"""[A-Z0-9_\-]*)
    (?P<sep>(?P<nq>\\*["'])?\s*[:=][ \t]*)
    (?:
        (?P<q>["'])(?P<qval>(?:\\.|[^\\\n])*?)(?P=q)
      | (?P<eo>\\+)(?P<eq>["'])(?P<eval>[^\n]*?)(?P=eo)(?P=eq)
      | (?P<uo>\\*["'])(?P<uval>[^\n]*)
      | (?P<value>[^\s"'\\]+(?:\\(?!["'])[^\s"'\\]*)*[^\n]*)
    )
    """)

# --token VALUE, --api-key "VALUE", -password VALUE: a secret-named flag and
# its value separated by whitespace. A value that starts with "-" is the next flag.
_FLAG = re.compile(
    r"""(?ix)
    (?<![A-Za-z0-9_\-])
    (?P<flag>--?[A-Z0-9_\-]*""" + _SECRET_WORD + r"""[A-Z0-9_\-]*)
    (?P<sp>[ \t]+)
    (?:
        (?P<q>\\*["'])(?P<qval>[^\n]*?)(?P=q)
      | (?P<value>[^\s"'\-][^\s"']*)
    )
    """)


# A secret-named setting whose value is a plain number is a count or a limit
# when its name says so (token_limit=200000, TOKEN_BUDGET: 1000000,
# max_token=128000); any other numeric value under a secret name is a secret.
_COUNT_NAME = re.compile(
    r"(?i)(?:^|[_\-])(?:max|min|num|n|total|count|counts|limit|limits|budget|usage|len|length|"
    r"size|ttl|expiry|expires|timeout|lifetime|refresh|bucket|rate)(?:[_\-]|$)")


def _plausible(value: str, minimum: int, name: str = "") -> bool:
    """A value under a secret name is a secret when it is long enough. Digits
    count too (api_key: 12345678, PIN=482913), but a number needs at least six
    digits and a name that does not say it is a count."""
    if value.startswith("[REDACTED:") or len(value) < minimum:
        return False
    if value.isdigit():
        return len(value) >= 6 and not _COUNT_NAME.search(name.lstrip("-"))
    return True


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
        name = m.group("name")
        head = name + m.group("sep")
        if m.group("q") is not None:
            if not _plausible(m.group("qval"), 4, name):
                return m.group(0)
            count += 1
            return f"{head}{m.group('q')}{mark}{m.group('q')}"
        if m.group("eq") is not None:
            if not _plausible(m.group("eval"), 4, name):
                return m.group(0)
            close = m.group("eo") + m.group("eq")
            count += 1
            return f"{head}{close}{mark}{close}"
        if m.group("uo") is not None:
            if not _plausible(m.group("uval").rstrip(), 4, name):
                return m.group(0)
            count += 1
            return f"{head}{m.group('uo')}{mark}"
        rest = m.group("value")
        word = re.match(r"[^\s\"'\\]+(?:\\(?![\"'])[^\s\"'\\]*)*", rest).group(0)
        # The value group runs to the end of the line; text after the first
        # word is scanned again unless the whole line is redacted.
        tail = rest[len(word):]
        yaml_style = m.group("nq") is None and "=" not in m.group("sep")
        if yaml_style and not word.isdigit():
            # A phrase password: the whole rest of the line.
            value = rest.rstrip()
            if _plausible(value, 6, name):
                count += 1
                return f"{head}{mark}{rest[len(value):]}"
        elif _plausible(word, 6, name):
            # After "=", or a number after "NAME:": the first word only.
            count += 1
            return f"{head}{mark}{_ASSIGNMENT.sub(_assign, tail)}"
        return f"{head}{word}{_ASSIGNMENT.sub(_assign, tail)}"

    text = _ASSIGNMENT.sub(_assign, text)

    def _flag(m: re.Match[str]) -> str:
        nonlocal count
        mark = MARK.format(kind="flag")
        flag = m.group("flag")
        head = flag + m.group("sp")
        if m.group("q") is not None:
            if not _plausible(m.group("qval"), 4, flag):
                return m.group(0)
            count += 1
            return f"{head}{m.group('q')}{mark}{m.group('q')}"
        if not _plausible(m.group("value"), 4, flag):
            return m.group(0)
        count += 1
        return f"{head}{mark}"

    text = _FLAG.sub(_flag, text)
    return text, count


# A whole list element that is a secret-named flag (["--token", VALUE]).
_FLAG_ELEMENT = re.compile(r"(?i)--?[A-Z0-9_\-]*" + _SECRET_WORD + r"[A-Z0-9_\-]*")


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
            return self._list(obj, limit)
        if isinstance(obj, dict):
            out = {}
            for k, v in obj.items():
                key = self.text(str(k))
                out[key] = self._secret(v) if is_secret_key(str(k)) else self.value(v, limit)
            return out
        return obj

    def _list(self, items: list, limit: int | None) -> list:
        """An argv-style list keeps a flag and its value in separate elements
        (["--token", VALUE], ["-H", "Authorization: ..."]), which text redaction
        never sees together: the string after a secret-named flag element is
        redacted whole. One that starts with "-" is the next flag."""
        out = []
        after_flag = None
        for v in items:
            if (after_flag is not None and isinstance(v, str) and not v.startswith("-")
                    and _plausible(v, 4, after_flag)):
                self.count += 1
                out.append(MARK.format(kind="flag"))
            else:
                out.append(self.value(v, limit))
            after_flag = v if isinstance(v, str) and _FLAG_ELEMENT.fullmatch(v) else None
        return out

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
