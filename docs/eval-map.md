# Evaluation map

How the failure-analysis pipeline (ingest, trials, classification, evidence, grader controls, metrics, case studies, reports) fits onto the existing harness. Written in phase 1 (inventory) from the code as it stands; later phases update it. It describes the design only: no results are claimed here.

## What exists today

### Commands

| Command | What it does | Cost |
|---|---|---|
| `python -m harness list` | Tasks, check counts, mutant counts | free |
| `python -m harness validate [TASK] --runs N --backend local\|docker` | Grader QA: reference passes every run, starter (`noop`) and every mutant fail | free, ~6 min for `--runs 1` |
| `python -m harness run TASK --agent noop\|reference\|mutant:<name> --backend local` | A synthetic trial with a fixed solution; writes a full trial folder | free |
| `python -m harness run TASK --agent claude-code\|codex --backend docker` | A real agent trial | **paid; never run by the automation** |
| `python -m harness report RUN_DIR` | Writes and prints `summary.json` for one run folder | free |
| `python scripts/run_request.py plan\|trial\|merge\|summarize\|republish` | The GitHub Actions agent-runs workflow's steps | `trial` is paid |
| `python -m unittest discover -s tests -t .` | Harness unit tests (no compilation) | free |

### Modules

- `harness/task.py`: `Task` loaded from `tasks/<id>/task.toml`; `layout_problems()` (missing files, undeclared required checks, hidden file names leaked into the workspace, no mutants).
- `harness/agents.py`: `NoopAgent`, `ReferenceAgent`, `MutantAgent`, `ClaudeCodeAgent` (`claude -p ... --output-format stream-json`), `CodexAgent` (`codex exec --json`). Each returns `AgentRun(agent, returncode, seconds, timed_out, final_message, model, agent_version, turns, cost_usd)`.
- `harness/backends.py`: `LocalBackend`, `DockerBackend` (grader runs with `--network none`, hidden folder mounted read-only). Both return `Completed(returncode, stdout, stderr, seconds, timed_out)`.
- `harness/grade.py`: `parse_check_lines()` reads `CHECK <name> PASS|FAIL <detail>`; `grade()` adds the harness's `protected_files` check, fails unreported checks, flags undeclared ones, and scores 0 when a protected file changed.
- `harness/run.py`: `run_trial()` makes a fresh git-initialised workspace, runs the agent, writes the trial folder; `run_trials()` refuses code-running agents outside Docker unless `--allow-host-agents`.
- `harness/report.py`: `summarize()` (pass rate, mean score, mean time and turns, total cost, per-check failure counts), `merge_trials()`, `trial_label()`.
- `harness/validate.py`: grader QA described above.

### Trial folder (the unit every later phase consumes)

```
<run_dir>/trial-NN/
  workspace/              the agent's final workspace (git repo; starter is the first commit)
  changes.diff            git diff --stat -p against the starter
  final_message.md        the agent's last message
  transcript.jsonl        coding agents only: raw CLI event stream
  agent.stderr            coding agents only
  grade/workspace/        the grader's copy of workspace/ without .git (harness/grade.py, grade())
  grade/out/              files the grader wrote (backend.run_grader output folder)
  grade/grader.stdout     CHECK lines and build/sanitizer output
  grade/grader.stderr
  result.json             {task, agent, backend, started, agent_run{...}, grade{passed, score, checks[], seconds, grader_timed_out, unexpected_checks}}
                          plus requested_model when run through scripts/run_request.py
<run_dir>/summary.json    from harness.report.summarize
```

`grade/workspace/` is the grader's copy of the agent's files and `grade/out/` holds files the grader wrote, so neither may be read as agent files (that would count every file twice). The authoritative grader output is `grade/grader.stdout`, whose `CHECK` lines record each check.

**Published layout.** Real trials are pushed to the `run-results` branch by `scripts/publish_results.sh MERGED_DIR DEST_NAME`. The top folder is the destination name, not the request name:

- `agent-runs.yml`: `<UTC stamp>-<request>-<sha7>` (stamp `%Y%m%d-%H%M%S`, first 7 characters of the commit SHA)
- `republish.yml`: `<UTC stamp>-<request>-run<RUN_ID>`

So one request can appear in several top folders (for example `20261217-104330-...` and `20261217-104703-...`). Under it:

```
<dest>/
  SUMMARY.txt                         printed summaries
  run-request.toml | republish-request.toml
  <task>/<agent-label>/summary.json   one per agent and model (scripts/run_request.py summarize)
  <task>/<agent-label>/trial-NN/      trial folders as above, minus the dropped paths below
```

Published trials are not complete trial folders. `.github/workflows/agent-runs.yml` uploads `trials/` with `!trials/**/workspace/**`, `!trials/**/grade/out/hidden` and `!trials/**/grade/out/stress`, so **`workspace/` and `grade/workspace/` are absent from published trials** (confirmed on the `20261217-104703-...` folder), and so are `grade/out/hidden` and `grade/out/stress`. For a published trial, `changes.diff` is the only record of the agent's edits.

`<agent-label>` is `harness.report.trial_label(agent, requested_model)`. Local runs go to `runs/` (git-ignored).

### Representative task

`arbiter-stuck-owner` is the only task: 21 declared checks (including `protected_files` and `build`), 9 mutants, a TSan stress check, a hidden `grade.sh`. Every phase that needs one task uses it.

### Existing artifacts

- **Synthetic, free, reproducible:** trials from `noop`, `reference` and each `mutant:<name>` via `python -m harness run arbiter-stuck-owner --agent mutant:lifo --backend local`. They have no transcript, so ingestion fixtures for transcripts must be written by hand.
- **Real:** Claude Code trials exist only on the `run-results` branch. `tasks/arbiter-stuck-owner/FAILURES.md` in this tree covers only the 2-trial shakedown (`20261217-101113-stage-1-shakedown`). The Stage 1 trials to use are in the `20261217-104703-...` folder; ignore `20261217-104330-...`. They contain raw transcripts: read them in place, never copy them into `main`.
- **Not yet available:** Codex trajectories (needs `OPENAI_API_KEY`), any second task.

## Smallest integration design

1. **New code goes in a new subpackage, `harness/analysis/`**, with its own entry point `python -m harness.analysis <command>`. Existing modules stay as they are; where a phase needs a hook in them (for example a manifest written by `run_trials`), it adds an optional parameter with today's behaviour as the default.
2. **Inputs are trial folders, read-only.** Ingestion reads exactly these inputs of a trial: `result.json`, `transcript.jsonl` (when present), `final_message.md`, `changes.diff` (the source of the agent's edits for real trials), the agent's `workspace/` when present (optional: published trials have none), and `grade/grader.stdout` as the grader output. An absent `workspace/` is recorded as `workspace: null` with `workspace_missing_reason: "dropped_by_publish"`, not as an infrastructure failure. It writes normalised records only to the output folder from point 3; trial folders are never modified.
3. **Outputs go to a chosen output folder** (default under `runs/analysis/`, git-ignored). Only curated, redacted summaries are copied to `results/` by a person.
4. **Fixtures live in `tests/fixtures/`**, every one marked synthetic in its own data (`"synthetic": true`), so a synthetic record can never be counted as a real run.
5. **Standard library only, Python 3.11+**, as `CLAUDE.md` requires. Tests stay offline: no agent CLI, no network, no compilation in unit tests (grader validation already covers compilation).

## Ingestion (phase 2)

`python -m harness.analysis ingest SRC [SRC ...] [--out DIR] [--source NAME] [--overwrite]` reads every `trial-NN/` under each `SRC` (a published `run-results` folder, a local run folder or one trial folder) and writes three files to `DIR` (default `runs/analysis/ingest`, git-ignored):

- `trials.jsonl`: one record per trial. IDs (`trial_id`, `run_id` = source, `task`, `agent`, `agent_label`, `requested_model`, `reported_model`, `agent_version`, `session_id`, `config_id` = first 12 hex of the SHA-256 of the `config` object), `budget` (`max_budget_usd`, `max_total_usd`, `trials_requested` from a `run-request.toml` at the source's top; republished folders have none, so they are `null` with `missing.budget`), `outcome_kind` (`passed`, `failed`, `infrastructure`, `unknown`) with its reason, `outcome` (checks, failed checks, sanitizer checks and sanitizer report counts in `grade/grader.stdout`, `check_lines_disagree` between `result.json` and the `CHECK` lines), `cost` (the agent's own estimate and token counts), `time`, `turns`, `interruptions` (timeout, return code, result subtype, truncated transcript, unfinished tool calls, permission denials, rate limiting, API errors, grader timeout), `rate_limit`, `tools` (calls by name, tool errors, test commands found by a regex, labelled heuristic), `transcript` (format, SHA-256, line, malformed and duplicate counts), `diff` (files, insertions, deletions, SHA-256), `workspace` / `workspace_missing_reason`, the redacted `final_message`, `missing` (field -> reason), `errors` and `redactions`.
- `events.jsonl`: one record per transcript line, `event_id = <trial_id>#<line>`, with type, tool name, tool use id, error flag and redacted excerpts (at most 2000 characters) of tool inputs and outputs. Unparseable lines are `type: "malformed"`; repeated events (same `uuid`, same Codex item and phase, or the identical line) are kept with `duplicate: true` and not counted twice.
- `ingest-report.json`: counts of trials (real, synthetic, unknown provenance), events, outcome kinds, malformed lines, duplicates, truncated transcripts, redactions, and skipped inputs.

Rules the code follows:

- **Read-only inputs.** Files are only read; symlinks are not followed; `--out` inside a source is refused, and existing outputs are kept unless `--overwrite`.
- **Synthetic is explicit.** A trial is synthetic when its `result.json` says `"synthetic": true`, when its agent is a fixed solution (`noop`, `reference`, `mutant:<name>`), or when a `SYNTHETIC` file sits at the source's top. A trial with no readable `result.json` is `unknown` and never counted as a real trial.
- **Missing stays missing.** Codex reports no cost or model, so those are `null` with `not_reported_by_agent`; a missing file is `file_absent`.
- **Duplicates.** A `trial_id` seen twice in one ingest is skipped and listed in the report; a trial whose transcript is byte-identical to another's gets `duplicate_of`.
- **Truncation.** A last line without a newline that doesn't parse is `last_line_incomplete`; a transcript with no terminal event (Claude Code `result`, Codex `turn.completed` or `turn.failed`) is `no_terminal_event`.
- **Redaction** (`harness/analysis/redact.py`) runs on every stored string before it is cut short: Anthropic, OpenAI, GitHub, AWS, Slack, Google, Stripe (`sk_live_`, `sk_test_`, `rk_live_`, `rk_test_`), GitLab (`glpat-`), Hugging Face (`hf_`) and npm (`npm_`) keys, JWTs, bearer tokens, `Authorization: Basic` credentials, the credential after any other scheme word in an `Authorization` or `Proxy-Authorization` header (`token`, `Digest`, `AWS4-HMAC-SHA256`, with its comma-separated parameters; the scheme word stays), credentials in URLs, private key blocks, and `NAME=value`, `NAME: value` or `"name": "value"` where the name (case-insensitive, `_` or `-`, such as `x-api-key` or `auth-token`) holds `API_KEY`, `TOKEN`, `SECRET`, `PASSWORD`, `PASSWD`, `CREDENTIAL` or `PIN` and the value is long enough (4 characters quoted, 6 unquoted). A purely numeric value is a secret too (`api_key: 12345678`, `PIN=482913`) when it has at least six digits and the name does not say it is a count or limit (`token_limit`, `TOKEN_BUDGET`, `max_token`, `*_count`, `*_ttl` stay). Quotes may be backslash-escaped, at any depth (`NAME=\"value\"`, `\"name\": \"value\"`), as in raw malformed or truncated JSON lines and JSON-in-JSON tool output. A quoted value is redacted up to its matching closing quote, spaces and escaped quotes included; a quote that does not close on its line (a truncated line) is redacted to the end of the line. An unquoted value after `=` or after a quoted JSON key is redacted up to whitespace or a quote, so commas and semicolons in it are covered; an unquoted value after a bare `NAME:` (YAML, HTTP headers) is redacted to the end of the line, so a password with spaces is covered, at the cost of also hiding prose such as `token: it refills` (a purely numeric first word, such as `token: 5`, is kept). Secret-named command-line flags followed by whitespace (`--token VALUE`, `--api-key "VALUE"`, `--password VALUE`) are redacted; a value starting with `-` is taken as the next flag. In a JSON list (an argv array such as `["--token", VALUE]`) the string element after a secret-named flag element is redacted whole, by the same value rules. In nested JSON (tool inputs, Codex changes, config, `run-request.toml`) every string under a key with such a name is replaced whole, at any depth. `TOKEN` followed by a letter (`input_tokens`, `tokenizer`, `--max-tokens`) is not a secret name, so token counts stay readable. A password glued to `-p` (`-p<password>`) is redacted only after `mysql`, `mysqldump`, `mysqladmin`, `mariadb` or `sshpass`, because elsewhere the same shape is common harmless text in this repository (`-pthread`). Inputs keep their original text.
- **Codex format.** The Codex parser follows the `codex exec --json` event names (`thread.started`, `item.started`, `item.completed`, `turn.completed`, `turn.failed`, `error`); no real Codex transcript exists yet, so it is checked only against the synthetic fixture.

Fixtures are in `tests/fixtures/ingest/` (see its README); the redaction tests build their fake secrets at run time.

## Trust boundaries

| Source | Trust | Handling |
|---|---|---|
| `tasks/*/hidden/`, `reference/`, `mutants/` | trusted, secret from agents | never copied into a workspace, a report or a prompt sent to a model |
| `transcript.jsonl`, `final_message.md`, `changes.diff`, agent workspace | untrusted (agent-written) | parsed as data; never executed or followed; secrets redacted before storage |
| `grade/grader.stdout` | semi-trusted | only `CHECK` lines are authoritative; other text is diagnostic |
| `result.json` fields the agent CLI reported (`model`, `cost_usd`, `turns`) | self-reported | kept as reported, labelled as such; missing stays missing (`null`), never guessed |
| Environment credentials | secret | never read by analysis code; redaction patterns cover API keys and OAuth tokens |

## Schema decisions

- Every normalised record carries `schema_version` (integer, starts at 1) and `synthetic` (bool).
- Stable IDs: `trial_id = <source>/<task>/<agent-label>/trial-NN`, where `<source>` is the full published folder name (`<UTC stamp>-<request>-<sha7>` or `<UTC stamp>-<request>-run<ID>`) for `run-results` trials, or `local/<run folder name>` for local runs. Using the full folder name, not the request name, keeps republished runs distinct and stable. Event IDs are `<trial_id>#<line number>` in the original transcript.
- Missing values are `null` with no default; the reason, when known, goes in a sibling `*_missing_reason` field.
- Infrastructure failures (agent timeout before any edit, missing credentials, grader timeout) are a separate outcome, not an agent failure.
- Taxonomy labels, attributions and review status are versioned with the taxonomy, so a record can be re-classified without losing the old labels.

## Test commands

```sh
python -m unittest discover -s tests -t . -v           # fast, offline
python -m harness validate --runs 1 --backend local     # grader QA, compiles with sanitizers
```

The controller runs both after each phase. Paid commands (`--agent claude-code`, `--agent codex`, `scripts/run_request.py trial`) are never part of a test.

## Acceptance checklist

- [ ] Every path listed under "Paths this map relies on" exists (checked by `tests/test_eval_map.py`).
- [ ] Unit tests and `validate --runs 1 --backend local` pass.
- [ ] No existing module, test, task file or protected path is changed by phase 1.
- [ ] Later phases: each adds its code under `harness/analysis/`, its fixtures under `tests/fixtures/`, its tests under `tests/`, and updates this map.
- [ ] Nothing reports a model result from synthetic data.

## Paths this map relies on

- `harness/task.py`
- `harness/agents.py`
- `harness/backends.py`
- `harness/grade.py`
- `harness/run.py`
- `harness/report.py`
- `harness/validate.py`
- `harness/__main__.py`
- `scripts/run_request.py`
- `scripts/publish_results.sh`
- `.github/workflows/agent-runs.yml`
- `.github/workflows/republish.yml`
- `tasks/arbiter-stuck-owner/task.toml`
- `tasks/arbiter-stuck-owner/hidden/grade.sh`
- `tasks/arbiter-stuck-owner/FAILURES.md`
- `docs/writing-tasks.md`
- `run-request.example.toml`
- `tests/test_harness.py`
- `harness/analysis/ingest.py`
- `harness/analysis/redact.py`
- `harness/analysis/__main__.py`
- `tests/test_ingest.py`
- `tests/fixtures/ingest/README.md`
