"""Ingestion of trial folders (harness/analysis). Offline: fixtures only, no agents, no compiling."""
import hashlib
import io
import json
import os
import shutil
import tempfile
import unittest
import unittest.mock
from contextlib import redirect_stdout
from pathlib import Path

from harness.analysis import SCHEMA_VERSION, ingest
from harness.analysis.__main__ import main as cli
from harness.analysis.ingest import classify, find_trials, parse_transcript, source_id, _Ctx
from harness.analysis.redact import Redactor, redact

FIXTURES = Path(__file__).resolve().parent / "fixtures" / "ingest"
PUB_NAME = "20261201-000000-synthetic-fixture-abc1234"
PUB = FIXTURES / PUB_NAME
LOCAL = FIXTURES / "local-run"
SONNET = PUB / "arbiter-stuck-owner" / "claude-code-claude-sonnet-5-5"
CODEX = PUB / "arbiter-stuck-owner" / "codex" / "trial-01"


def tree_hash(root: Path) -> str:
    h = hashlib.sha256()
    for p in sorted(root.rglob("*")):
        h.update(str(p.relative_to(root)).encode())
        if p.is_file():
            h.update(p.read_bytes())
    return h.hexdigest()


def by_id(result: dict) -> dict:
    return {t["trial_id"]: t for t in result["trials"]}


# Built at run time so no credential-shaped string is stored in the repository.
def fake_secrets() -> dict[str, str]:
    tail = "Q7xZ" * 8
    return {
        "anthropic": "sk-ant-" + "oat01-" + tail,
        "openai": "sk-" + "proj-" + tail,
        "github": "gh" + "p_" + tail,
        "aws": "AKIA" + "Q7XZQ7XZQ7XZQ7XZ",
        "env": "CLAUDE_CODE_OAUTH_TOKEN=" + "plain" + tail,
        "bearer": "Authorization: Bearer " + "abc" + tail,
        "stripe_live": "sk_" + "live_" + tail,
        "stripe_test": "sk_" + "test_" + tail,
        "stripe_restricted": "rk_" + "live_" + tail,
        "gitlab": "gl" + "pat-" + tail[:20],
        "huggingface": "h" + "f_" + tail + "Ab",
        "npm": "np" + "m_" + tail + "Abcd",
        "private_key_name": "SSH_PRIVATE_KEY=" + "plain" + tail,
        "encryption_key_name": "ENCRYPTION_KEY=" + "plain" + tail,
        "db_pass": "DB_PASS=" + "plain" + tail,
        "mysql_pwd": "MYSQL_PWD=" + "plain" + tail,
        "gpg_passphrase": "GPG_PASSPHRASE=" + "plain" + tail,
        "cookie": "Cookie: session=" + "plain" + tail,
        "curl_user": "curl -s --user=admin:" + "plain" + tail,
    }


class FixtureIngestTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.result = ingest([PUB, LOCAL])
        cls.trials = by_id(cls.result)

    def test_every_fixture_trial_is_found_and_synthetic(self):
        self.assertEqual(len(self.result["trials"]), 6)
        self.assertTrue(all(t["synthetic"] for t in self.result["trials"]))
        self.assertTrue(all(e["synthetic"] for e in self.result["events"]))
        self.assertEqual(self.result["report"]["real_trials"], 0)

    def test_versioned(self):
        for t in self.result["trials"]:
            self.assertEqual(t["schema_version"], SCHEMA_VERSION)
            self.assertIn("ingest_version", t)
        self.assertEqual(self.result["report"]["schema_version"], SCHEMA_VERSION)

    def test_ids(self):
        tid = f"{PUB_NAME}/arbiter-stuck-owner/claude-code-claude-sonnet-5-5/trial-01"
        t = self.trials[tid]
        self.assertEqual(t["run_id"], PUB_NAME)
        self.assertEqual(t["requested_model"], "claude-sonnet-5-5")
        self.assertEqual(t["reported_model"], "claude-sonnet-5-5")
        self.assertEqual(t["agent_version"], "9.9.9-synthetic")
        self.assertEqual(t["session_id"], "sess-synth-1")
        self.assertEqual(len(t["config_id"]), 12)
        self.assertIn("local/local-run/arbiter-stuck-owner/noop/trial-01", self.trials)
        ids = [e["event_id"] for e in self.result["events"]]
        self.assertEqual(len(ids), len(set(ids)))
        self.assertIn(f"{tid}#1", ids)

    def test_clean_pass(self):
        t = self.trials[f"{PUB_NAME}/arbiter-stuck-owner/claude-code-claude-sonnet-5-5/trial-01"]
        self.assertEqual(t["outcome_kind"], "passed")
        self.assertEqual(t["cost"]["cost_usd"], 0.25)
        self.assertEqual(t["cost"]["tokens"]["output_tokens"], 900)
        self.assertEqual(t["tools"]["calls"], {"Bash": 1, "Edit": 1})
        self.assertEqual(t["tools"]["errors"], 1)
        self.assertEqual(t["tools"]["test_commands"], 1)
        self.assertEqual(t["time"]["duration_ms"], 61000)
        self.assertEqual(t["budget"]["max_budget_usd"], 2.5)
        self.assertEqual(t["budget"]["max_total_usd"], 10)
        self.assertEqual(t["rate_limit"]["five_hour"]["utilization"], 0.12)
        self.assertEqual(t["diff"]["files_changed"], 2)
        self.assertEqual((t["diff"]["insertions"], t["diff"]["deletions"]), (3, 1))
        self.assertIsNone(t["workspace"])
        self.assertEqual(t["workspace_missing_reason"], "dropped_by_publish")
        self.assertFalse(t["interruptions"]["transcript_truncated"])
        self.assertEqual(t["missing"], {})

    def test_failed_trial_with_bad_transcript(self):
        t = self.trials[f"{PUB_NAME}/arbiter-stuck-owner/claude-code-claude-sonnet-5-5/trial-02"]
        self.assertEqual(t["outcome_kind"], "failed")
        self.assertEqual(sorted(t["outcome"]["failed_checks"]), ["fifo_order", "stress_tsan"])
        self.assertFalse(t["outcome"]["sanitizer"]["passed"])
        self.assertEqual(t["outcome"]["sanitizer"]["reports_in_grader_stdout"], {"ThreadSanitizer": 3})
        self.assertEqual(t["transcript"]["malformed_lines"], 2)
        self.assertEqual(t["transcript"]["duplicate_events"], 1)
        self.assertTrue(t["interruptions"]["transcript_truncated"])
        self.assertEqual(t["interruptions"]["transcript_truncated_reason"], "last_line_incomplete")
        self.assertTrue(t["interruptions"]["agent_timed_out"])
        self.assertEqual(t["interruptions"]["agent_returncode"], 124)
        # A repeated event is not counted twice.
        self.assertEqual(t["tools"]["errors"], 1)
        self.assertIsNone(t["turns"])
        self.assertIsNone(t["cost"]["tokens"])

    def test_codex_missing_values_are_null_with_reasons(self):
        t = self.trials[f"{PUB_NAME}/arbiter-stuck-owner/codex/trial-01"]
        self.assertEqual(t["transcript"]["format"], "codex-exec-json")
        self.assertIsNone(t["cost"]["cost_usd"])
        self.assertEqual(t["missing"]["cost_usd"], "not_reported_by_agent")
        self.assertIsNone(t["reported_model"])
        self.assertIsNone(t["agent_version"])
        self.assertEqual(t["session_id"], "thread-synth-1")
        self.assertEqual(t["tools"]["calls"], {"command_execution": 1, "file_change": 1})
        self.assertEqual(t["tools"]["errors"], 1)
        self.assertEqual(t["transcript"]["duplicate_events"], 1)
        self.assertEqual(t["cost"]["tokens"]["input_tokens"], 1200)
        self.assertIsNone(t["budget"]["max_budget_usd"])

    def test_fixed_solution_has_workspace_and_no_transcript(self):
        t = self.trials["local/local-run/arbiter-stuck-owner/noop/trial-01"]
        self.assertEqual(t["workspace"], {"present": True})
        self.assertIsNone(t["transcript"])
        self.assertEqual(t["missing"]["transcript"], "not_a_coding_agent")
        self.assertEqual(t["missing"]["budget"], "run_request_not_in_source")
        self.assertTrue(t["diff"]["empty"])

    def test_broken_and_missing_result_json(self):
        broken = self.trials["local/local-run/unknown-task/unknown-agent/trial-02"]
        self.assertEqual(broken["outcome_kind"], "unknown")
        self.assertEqual(broken["missing"]["result_json"], "unreadable")
        self.assertTrue(broken["errors"])
        absent = self.trials["local/local-run/unknown-task/unknown-agent/trial-03"]
        self.assertEqual(absent["missing"]["result_json"], "file_absent")
        self.assertIsNone(absent["task"])
        self.assertIsNone(absent["outcome"]["passed"])


class ImmutabilityAndCliTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def run_cli(self, *args) -> int:
        with redirect_stdout(io.StringIO()):
            return cli(list(args))

    def test_inputs_unchanged_and_outputs_written(self):
        before = tree_hash(FIXTURES)
        out = self.tmp / "out"
        self.assertEqual(self.run_cli("ingest", str(PUB), str(LOCAL), "--out", str(out)), 0)
        self.assertEqual(tree_hash(FIXTURES), before)
        trials = [json.loads(line) for line in (out / "trials.jsonl").read_text().splitlines()]
        self.assertEqual(len(trials), 6)
        report = json.loads((out / "ingest-report.json").read_text())
        self.assertEqual(report["trials"], 6)
        self.assertTrue((out / "events.jsonl").read_text())

    def test_refuses_to_overwrite(self):
        out = self.tmp / "out"
        self.run_cli("ingest", str(LOCAL), "--out", str(out))
        with self.assertRaises(SystemExit):
            self.run_cli("ingest", str(LOCAL), "--out", str(out))
        self.assertEqual(self.run_cli("ingest", str(LOCAL), "--out", str(out), "--overwrite"), 0)

    def test_refuses_output_inside_input(self):
        src = self.tmp / "src"
        shutil.copytree(LOCAL, src)
        before = tree_hash(src)
        with redirect_stdout(io.StringIO()), self.assertRaises(SystemExit):
            with open(os.devnull, "w") as null, unittest.mock.patch("sys.stderr", null):
                cli(["ingest", str(src), "--out", str(src / "analysis")])
        self.assertEqual(tree_hash(src), before)
        self.assertFalse((src / "analysis").exists())

    def test_source_names(self):
        self.assertEqual(source_id(PUB), PUB_NAME)
        self.assertEqual(source_id(LOCAL), "local/local-run")
        self.assertEqual(source_id(LOCAL, "given"), "given")
        self.assertEqual(source_id(Path("/x/20261217-104703-stage-1-run50029731304")),
                         "20261217-104703-stage-1-run50029731304")


class EdgeCaseTest(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.src = self.tmp / PUB_NAME
        shutil.copytree(PUB, self.src)
        self.trial = self.src / "arbiter-stuck-owner" / "claude-code-claude-sonnet-5-5" / "trial-01"

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def one(self, trial_name="trial-01"):
        return by_id(ingest([self.src]))[
            f"{PUB_NAME}/arbiter-stuck-owner/claude-code-claude-sonnet-5-5/{trial_name}"]

    def test_secrets_are_redacted_everywhere(self):
        secrets = fake_secrets()
        blob = "\n".join(secrets.values())
        lines = self.trial.joinpath("transcript.jsonl").read_text().splitlines()
        event = json.loads(lines[3])
        event["message"]["content"][0]["content"] = "env dump:\n" + blob
        lines[3] = json.dumps(event)
        self.trial.joinpath("transcript.jsonl").write_text("\n".join(lines) + "\n")
        self.trial.joinpath("final_message.md").write_text("token was " + secrets["anthropic"])
        with self.trial.joinpath("changes.diff").open("a") as f:
            f.write("+const char* k = \"" + secrets["openai"] + "\";\n")
        result_path = self.trial / "result.json"
        r = json.loads(result_path.read_text())
        r["grade"]["checks"][1]["detail"] = "leaked " + secrets["github"]
        result_path.write_text(json.dumps(r))

        out = self.tmp / "out"
        with redirect_stdout(io.StringIO()):
            cli(["ingest", str(self.src), "--out", str(out)])
        written = "".join(p.read_text() for p in out.iterdir())
        for name, secret in secrets.items():
            value = secret.split("=", 1)[-1].split("Bearer ")[-1]
            self.assertNotIn(value, written, name)
        self.assertIn("[REDACTED:", written)
        report = json.loads((out / "ingest-report.json").read_text())
        self.assertGreaterEqual(report["redactions"], len(secrets) + 3)
        # The input still holds the secret: originals are never rewritten.
        self.assertIn(secrets["anthropic"], self.trial.joinpath("final_message.md").read_text())

    def test_secret_named_keys_are_redacted_at_any_depth(self):
        # A secret whose shape no pattern knows, held only by its key name, in a
        # nested tool_use input and in the run-request.toml at the source's top.
        plain = "plain" + "Q7xZ" * 6
        lines = self.trial.joinpath("transcript.jsonl").read_text().splitlines()
        event = json.loads(lines[1])
        event["message"]["content"][0]["input"] = {
            "command": "deploy", "env": {"service": {"X-Api-Key": plain, "Auth-Token": [plain]}}}
        lines[1] = json.dumps(event)
        self.trial.joinpath("transcript.jsonl").write_text("\n".join(lines) + "\n")
        with self.src.joinpath("run-request.toml").open("a") as f:
            f.write('\n[credentials]\ndeploy_password = "' + plain + '"\n')

        out = self.tmp / "out"
        with redirect_stdout(io.StringIO()):
            cli(["ingest", str(self.src), "--out", str(out)])
        written = "".join(p.read_text() for p in out.iterdir())
        self.assertNotIn(plain, written)
        self.assertIn("[REDACTED:key]", written)
        self.assertIn('"command": "deploy"', written.replace('\\"', '"'))

        from harness.analysis.ingest import load_request
        request, missing = load_request(self.src, Redactor())
        self.assertIsNone(missing)
        self.assertEqual(request["credentials"]["deploy_password"], "[REDACTED:key]")

    def test_duplicate_trial_ids_are_skipped(self):
        result = ingest([self.src, self.src])
        self.assertEqual(len(result["trials"]), 3)
        reasons = [s["reason"] for s in result["report"]["skipped"]]
        self.assertEqual(reasons, ["duplicate_trial_id"] * 3)

    def test_skipped_path_is_redacted(self):
        value = "plain" + "Q7xZ" * 4
        missing = self.tmp / ("API_KEY=" + value)
        result = ingest([missing])
        skipped = result["report"]["skipped"]
        self.assertEqual([s["reason"] for s in skipped], ["not_a_directory"])
        self.assertNotIn(value, json.dumps(result))
        self.assertIn("[REDACTED:", skipped[0]["path"])

    def test_identical_transcripts_are_flagged(self):
        shutil.copytree(self.trial, self.trial.parent / "trial-09")
        t = self.one("trial-09")
        self.assertTrue(t["duplicate_of"].endswith("/trial-01"))

    def test_symlinked_input_is_not_followed(self):
        outside = self.tmp / "outside.jsonl"
        outside.write_text('{"type":"result","subtype":"success"}\n')
        (self.trial / "transcript.jsonl").unlink()
        (self.trial / "transcript.jsonl").symlink_to(outside)
        t = self.one()
        self.assertIsNone(t["transcript"])
        self.assertTrue(any("symlink" in e for e in t["errors"]))

    def test_missing_terminal_event_is_truncation(self):
        lines = self.trial.joinpath("transcript.jsonl").read_text().splitlines()
        self.trial.joinpath("transcript.jsonl").write_text("\n".join(lines[:-1]) + "\n")
        t = self.one()
        self.assertTrue(t["interruptions"]["transcript_truncated"])
        self.assertEqual(t["interruptions"]["transcript_truncated_reason"], "no_terminal_event")
        self.assertEqual(t["cost"]["cost_usd"], 0.25)   # still the reported value from result.json

    def test_grader_stdout_disagreement_is_reported(self):
        # Negative control: result.json says fifo_order passed, the grader says it failed.
        stdout = self.trial / "grade" / "grader.stdout"
        stdout.write_text(stdout.read_text().replace("CHECK fifo_order PASS", "CHECK fifo_order FAIL x"))
        self.assertEqual(self.one()["outcome"]["check_lines_disagree"], ["fifo_order"])

    def test_trial_without_marker_or_result_is_not_counted_real(self):
        local = self.tmp / "plain"
        shutil.copytree(LOCAL, local)
        (local / "SYNTHETIC").unlink()
        rep = ingest([local])["report"]
        self.assertEqual(rep["real_trials"], 0)
        self.assertEqual(rep["unknown_provenance_trials"], 2)

    def test_trial_folders_inside_workspaces_are_ignored(self):
        (self.trial / "workspace" / "trial-77").mkdir(parents=True)
        (self.trial / "grade" / "out" / "trial-78").mkdir(parents=True)
        names = [p.name for p in find_trials(self.src)]
        self.assertNotIn("trial-77", names)
        self.assertNotIn("trial-78", names)

    def test_malformed_only_transcript(self):
        ctx = _Ctx("t", Redactor())
        s, events = parse_transcript(b"\x00\xff not json\n[1,2]\n", ctx)
        self.assertEqual(s.malformed_lines, 2)
        self.assertEqual(s.events, 0)
        self.assertEqual([e["type"] for e in events], ["malformed", "malformed"])

    def test_truncated_line_with_escaped_quote_secret(self):
        # A transcript cut off mid-line: the raw JSON text holds the secret behind
        # backslash-escaped quotes, which no JSON parser will unescape for us.
        plain = "plain" + "Q7xZ" * 6
        path = self.trial / "transcript.jsonl"
        lines = path.read_text().splitlines()
        lines.append('{"type":"user","message":{"content":"export API_KEY=\\"' + plain + '\\" && '
                     '\\"db_password\\": \\"' + plain + '2')
        path.write_text("\n".join(lines))
        out = self.tmp / "out"
        with redirect_stdout(io.StringIO()):
            cli(["ingest", str(self.src), "--out", str(out)])
        events = (out / "events.jsonl").read_text()
        self.assertNotIn(plain, events)
        self.assertIn("[REDACTED:assignment]", events)
        self.assertIn('"malformed"', events)


class ClassifyTest(unittest.TestCase):
    def outcome(self, passed=False, timed=False):
        return {"passed": passed, "grader_timed_out": timed}

    def test_kinds(self):
        empty = {"empty": True}
        edited = {"empty": False}
        self.assertEqual(classify(True, self.outcome(True), {}, edited, False)[0], "passed")
        self.assertEqual(classify(True, self.outcome(), {}, edited, False)[0], "failed")
        self.assertEqual(classify(True, self.outcome(timed=True), {}, edited, False),
                         ("infrastructure", "grader_timed_out"))
        self.assertEqual(classify(True, self.outcome(), {"agent_timed_out": True}, empty, False),
                         ("infrastructure", "agent_timed_out_before_any_edit"))
        # Negative control: a timeout after edits is the agent's failure, not infrastructure.
        self.assertEqual(classify(True, self.outcome(), {"agent_timed_out": True}, edited, False)[0], "failed")
        self.assertEqual(classify(False, self.outcome(), {}, None, False)[0], "unknown")


class RedactTest(unittest.TestCase):
    def test_each_secret_shape(self):
        for name, secret in fake_secrets().items():
            with self.subTest(name=name):
                text, n = redact(f"before {secret} after")
                self.assertGreaterEqual(n, 1)
                self.assertIn("before ", text)
                self.assertIn("[REDACTED:", text)

    def test_key_pass_cookie_and_curl_shapes(self):
        value = "abc" + "Q7xZ" * 4
        for text in ["PRIVATE_KEY=" + value, "ENCRYPTION_KEY=" + value, "SIGNING_KEY: " + value,
                     "SSH_KEY=" + value, "ACCESS_KEY=" + value, "Private-Key: " + value,
                     '"private_key": "' + value + '"', "DB_PASS=" + value, "MYSQL_PWD=" + value,
                     "GPG_PASSPHRASE=" + value, "Cookie: session=" + value + "; theme=dark",
                     "Set-Cookie: sid=" + value + "; Path=/", '"cookie": "sid=' + value + '"',
                     "curl -u admin:" + value + " https://example.test",
                     "curl --user admin:" + value + " https://example.test",
                     "curl -s --user=admin:" + value, "curl -u 'admin:" + value + "' x"]:
            with self.subTest(text=text):
                out, n = redact(text)
                self.assertNotIn(value, out)
                self.assertEqual(n, 1)
        # Negative controls: non-secret *_key names, test results, the working
        # directory and other -u flags stay readable.
        for text in ["primary_key: user_id_column", "sort_key=created_at_ts",
                     "cache_key: arbiter_owner", "PASS: test_owner_timeout",
                     "PWD=/home/user/project", "sort -u names.txt", "git push -u origin main",
                     "curl -u admin https://example.test"]:
            with self.subTest(text=text):
                self.assertEqual(redact(text), (text, 0))

    def test_private_key_block(self):
        block = "-----BEGIN RSA PRIVATE KEY-----\nMIIabc\n-----END RSA PRIVATE KEY-----"
        text, n = redact("x " + block + " y")
        self.assertEqual((text, n), ("x [REDACTED:private_key] y", 1))

    def test_ordinary_text_is_kept(self):
        # Negative controls: token counts, hashes, file names and prose stay as they are.
        for text in ['"cache_read_input_tokens": 133306', "commit 5e81cd7fb7ec",
                     "index 5b02cc4..e624e2b 100644", "max_tokens=128000",
                     "the token bucket refills", "src/arbiter.cpp", "sk-short"]:
            with self.subTest(text=text):
                self.assertEqual(redact(text), (text, 0))

    def test_hyphenated_names_and_basic_auth(self):
        value = "abc" + "Q7xZ" * 4
        for text in ["x-api-key: " + value, "api-key=" + value, "auth-token: " + value,
                     "X-API-KEY=" + value, '"api-key": "' + value + '"']:
            with self.subTest(text=text):
                out, n = redact(text)
                self.assertNotIn(value, out)
                self.assertEqual(n, 1)
        basic = "dXNlcjpwYXNzd29yZA=="
        out, n = redact("Authorization: Basic " + basic)
        self.assertEqual((out, n), ("Authorization: Basic [REDACTED:basic_auth]", 1))

    def test_quoted_value_with_spaces_and_unquoted_with_punctuation(self):
        out, n = redact('PASSWORD="correct horse battery" next')
        self.assertEqual((out, n), ('PASSWORD="[REDACTED:assignment]" next', 1))
        out, n = redact('"password": "p@ss,w0rd!" next')
        self.assertEqual((out, n), ('"password": "[REDACTED:assignment]" next', 1))
        out, n = redact("PASSWORD=p@ss,w0rd! next")
        self.assertEqual((out, n), ("PASSWORD=[REDACTED:assignment] next", 1))
        out, n = redact("db_password=semi;colon;pw")
        self.assertEqual((out, n), ("db_password=[REDACTED:assignment]", 1))

    def test_assignment_negative_controls(self):
        # Prose about basic auth, compiler flags and token counts are not secrets.
        for text in ["basic setup steps", "Authorization: Basic", "g++ -pthread -O2 main.cpp",
                     "input_tokens: 5000", "tokenizer=cl100kbase", '"max_tokens": "128000"',
                     'password: ""']:
            with self.subTest(text=text):
                self.assertEqual(redact(text), (text, 0))

    def test_escaped_quotes(self):
        value = "abc" + "Q7xZ" * 4
        cases = {
            'TOKEN=\\"' + value + '\\" rest': 'TOKEN=\\"[REDACTED:assignment]\\" rest',
            '\\"api_key\\": \\"' + value + '\\", \\"n\\": 1':
                '\\"api_key\\": \\"[REDACTED:assignment]\\", \\"n\\": 1',
            '"api_key": "' + value + '", "n": 1': '"api_key": "[REDACTED:assignment]", "n": 1',
            # JSON-in-JSON: two levels of escaping.
            'SECRET=\\\\\\"' + value + '\\\\\\"': 'SECRET=\\\\\\"[REDACTED:assignment]\\\\\\"',
            # An escaped quote inside a plain quoted value does not end it.
            '"password": "a\\"b ' + value + '" next': '"password": "[REDACTED:assignment]" next',
            # A quote that never closes (truncated line) is redacted to the end of the line.
            'export TOKEN=\\"' + value + ' more\nnext': 'export TOKEN=\\"[REDACTED:assignment]\nnext',
        }
        for text, want in cases.items():
            with self.subTest(text=text):
                out, n = redact(text)
                self.assertNotIn(value, out)
                self.assertEqual((out, n), (want, 1))

    def test_secret_flags_with_whitespace(self):
        value = "abc" + "Q7xZ" * 4
        for text in ["tool --token " + value + " --verbose", "tool --api-key " + value,
                     "tool --password " + value, 'tool --auth-token "' + value + ' x"',
                     "mysql -u root -p" + value + " db", "sshpass -p" + value + " ssh host"]:
            with self.subTest(text=text):
                out, n = redact(text)
                self.assertNotIn(value, out)
                self.assertEqual(n, 1)
        self.assertEqual(redact("tool --token " + value + " --verbose")[0],
                         "tool --token [REDACTED:flag] --verbose")
        # Negative controls: the next flag, counts and flags with no secret name stay.
        for text in ["tool --token --verbose", "claude --max-tokens 128000", "--password 1234",
                     "g++ -pthread -O2 main.cpp", "tar -pxf archive.tar", "make -p all"]:
            with self.subTest(text=text):
                self.assertEqual(redact(text), (text, 0))

    def test_yaml_style_value_runs_to_end_of_line(self):
        out, n = redact("password: correct horse battery\nport: 5432")
        self.assertEqual((out, n), ("password: [REDACTED:assignment]\nport: 5432", 1))
        out, n = redact("x-api-key: abc" + "Q7xZ" * 4 + "  \nnext")
        self.assertEqual((out, n), ("x-api-key: [REDACTED:assignment]  \nnext", 1))
        # Negative controls: numbers and short values stay; a second secret on the
        # line after a rejected value is still found.
        for text in ["token: 5", "input_tokens: 5000", "password: no"]:
            with self.subTest(text=text):
                self.assertEqual(redact(text), (text, 0))
        out, n = redact("token: 5 then API_KEY=abc" + "Q7xZ" * 4)
        self.assertEqual((out, n), ("token: 5 then API_KEY=[REDACTED:assignment]", 1))
        out, n = redact("A_TOKEN=abcdefgh B_PASSWORD=xyzabcde")
        self.assertEqual(n, 2)

    def test_value_redacts_secret_keys_but_keeps_counts(self):
        red = Redactor()
        plain = "plain" + "Q7xZ" * 4
        config = {"agent": "claude-code", "input_tokens": 5, "tokenizer": "cl100k",
                  "env": [{"DB_PASSWORD": plain, "Api_Key": {"nested": plain}}],
                  "SECRET": 42, "github_token": "",
                  "headers": {"Cookie": plain, "Private-Key": plain},
                  "keys": {"ENCRYPTION_KEY": plain, "MYSQL_PWD": plain, "passphrase": plain,
                           "primary_key": "id", "sort_key": "ts"}}
        out = red.value(config)
        self.assertNotIn(plain, json.dumps(out))
        self.assertEqual(out["env"][0]["DB_PASSWORD"], "[REDACTED:key]")
        self.assertEqual(out["env"][0]["Api_Key"], {"nested": "[REDACTED:key]"})
        self.assertEqual((out["agent"], out["input_tokens"], out["tokenizer"]),
                         ("claude-code", 5, "cl100k"))
        self.assertEqual((out["SECRET"], out["github_token"]), (42, ""))
        self.assertEqual(out["headers"], {"Cookie": "[REDACTED:key]",
                                          "Private-Key": "[REDACTED:key]"})
        self.assertEqual(out["keys"]["primary_key"], "id")
        self.assertEqual(out["keys"]["sort_key"], "ts")
        self.assertEqual(red.count, 7)

    def test_authorization_with_other_schemes(self):
        cred = "abc" + "Q7xZ" * 4
        cases = {
            "Authorization: token " + cred + " then text":
                "Authorization: token [REDACTED:authorization] then text",
            "authorization: Digest username=\"bob\", realm=\"r\", response=\"" + cred + "\"":
                "authorization: Digest [REDACTED:authorization]",
            "Proxy-Authorization: Negotiate " + cred:
                "Proxy-Authorization: Negotiate [REDACTED:authorization]",
            "Authorization: AWS4-HMAC-SHA256 Credential=AKID/x, Signature=" + cred:
                "Authorization: AWS4-HMAC-SHA256 [REDACTED:authorization]",
            'curl -H "Authorization: token ' + cred + '" https://example.test':
                'curl -H "Authorization: token [REDACTED:authorization]" https://example.test',
            '{"Authorization": "token ' + cred + '", "n": 1}':
                '{"Authorization": "token [REDACTED:authorization]", "n": 1}',
            '{\\"Authorization\\": \\"Digest response=\\"' + cred + '\\"\\"}':
                '{\\"Authorization\\": \\"Digest [REDACTED:authorization]\\"}',
        }
        for text, want in cases.items():
            with self.subTest(text=text):
                out, n = redact(text)
                self.assertNotIn(cred, out)
                self.assertEqual((out, n), (want, 1))
        # Negative controls: a scheme word with no credential, and Bearer and
        # Basic, which keep their own kinds.
        for text in ["Authorization: Basic", "Authorization: Bearer", "Authorization: required",
                     "authorization header is missing"]:
            with self.subTest(text=text):
                self.assertEqual(redact(text), (text, 0))
        self.assertEqual(redact("Proxy-Authorization: Bearer " + cred),
                         ("Proxy-Authorization: Bearer [REDACTED:bearer]", 1))

    def test_numeric_secrets_under_secret_names(self):
        for text, want in {"api_key: 12345678": "api_key: [REDACTED:assignment]",
                           "token=12345678901234": "token=[REDACTED:assignment]",
                           "PIN=482913": "PIN=[REDACTED:assignment]",
                           '"password": "12345678"': '"password": "[REDACTED:assignment]"',
                           "DB_PASSWORD=987654 next": "DB_PASSWORD=[REDACTED:assignment] next",
                           "tool --pin 482913": "tool --pin [REDACTED:flag]"}.items():
            with self.subTest(text=text):
                self.assertEqual(redact(text), (want, 1))
        # Negative controls next to them: token counts, limits and budgets, short
        # numbers, and names that only contain "pin".
        for text in ["input_tokens: 5000", '"cache_read_input_tokens": 133306', "max_tokens=128000",
                     "token_limit=200000", "TOKEN_BUDGET: 1000000", "max_token=128000",
                     "token_count: 123456", "token: 5", "PIN: 1234", "--password 1234",
                     "spin=123456", "pinned: 1234567", "--token-limit 200000"]:
            with self.subTest(text=text):
                self.assertEqual(redact(text), (text, 0))

    def test_flag_and_value_in_separate_list_elements(self):
        red = Redactor()
        value = "abc" + "Q7xZ" * 4
        argv = ["curl", "--token", value, "-H", "Authorization: token " + value,
                "--api-key", "12345678", "-password", value, "--token", "--verbose",
                "--token-limit", "200000", "--max-tokens", "128000", "--name", value,
                "--secret", 42]
        out = red.value({"cmd": argv})["cmd"]
        # --name is not a secret flag, so its value stays; every other copy goes.
        self.assertEqual(json.dumps(out).count(value), 1)
        self.assertEqual(out, ["curl", "--token", "[REDACTED:flag]", "-H",
                               "Authorization: token [REDACTED:authorization]",
                               "--api-key", "[REDACTED:flag]", "-password", "[REDACTED:flag]",
                               "--token", "--verbose", "--token-limit", "200000",
                               "--max-tokens", "128000", "--name", value, "--secret", 42])
        self.assertEqual(red.count, 4)
        # A list that is not argv-like is left to text redaction.
        self.assertEqual(Redactor().value(["token", "abcdefgh"]), ["token", "abcdefgh"])

    def test_redactor_cuts_after_redacting(self):
        red = Redactor()
        secret = fake_secrets()["anthropic"]
        out = red.text("x" * 10 + secret, limit=15)
        self.assertNotIn(secret[:15], out)
        self.assertEqual(red.count, 1)


if __name__ == "__main__":
    unittest.main()
