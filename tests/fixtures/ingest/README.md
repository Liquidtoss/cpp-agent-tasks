# Ingestion fixtures (synthetic)

Hand-written trial folders for `tests/test_ingest.py`. **None of this is a real
agent run**: every `result.json` here carries `"synthetic": true`, and the
transcripts were written by hand in the shapes of Claude Code `stream-json` and
`codex exec --json` output. Never report numbers from these files.

- `20261201-000000-synthetic-fixture-abc1234/`: a published-style folder
  (no `workspace/`) with a `run-request.toml`.
  - `claude-code-claude-sonnet-5-5/trial-01`: clean pass.
  - `claude-code-claude-sonnet-5-5/trial-02`: failed checks, a ThreadSanitizer
    report, a malformed line, a repeated tool result and a cut-off last line.
  - `codex/trial-01`: Codex event stream, no cost reported, a failed command.
- `local-run/trial-01`: a fixed-solution (`noop`) trial with a workspace and no transcript.
- `local-run/trial-02`: `result.json` is not valid JSON.
- `local-run/trial-03`: no `result.json` at all.

A `SYNTHETIC` file at the top of each fixture folder marks every trial under it
synthetic, including the ones whose `result.json` is missing or broken.

Secrets for the redaction tests are generated inside the tests, not stored here.
