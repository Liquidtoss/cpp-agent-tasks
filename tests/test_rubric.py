"""Rubric grading with a fake judge: no network, no API key."""
import contextlib
import io
import json
import tempfile
import unittest
import urllib.error
from pathlib import Path
from unittest import mock

from harness import rubric
from harness.report import summarize
from harness.task import all_tasks, find

TASK = find("arbiter-stuck-owner")
ITEMS = rubric.parse_rubric((TASK.root / "rubric.md").read_text())

DIFF = """ src/arbiter.cpp | 2 +-
 1 file changed, 1 insertion(+), 1 deletion(-)

diff --git a/src/arbiter.cpp b/src/arbiter.cpp
--- a/src/arbiter.cpp
+++ b/src/arbiter.cpp
@@ -1,1 +1,1 @@
-  holder_.reset();
+  lease_start_ = clock_.now();  // restart the lease
"""

BUILD_NOISE = """diff --git a/build/CMakeCache.txt b/build/CMakeCache.txt
new file mode 100644
--- /dev/null
+++ b/build/CMakeCache.txt
@@ -0,0 +1 @@
+CMAKE_BUILD_TYPE:STRING=
diff --git a/build/liblift.a b/build/liblift.a
new file mode 100644
Binary files /dev/null and b/build/liblift.a differ
diff --git a/out.bin b/out.bin
new file mode 100644
GIT binary patch
literal 3
KcmZ?wNB{r;0RRL6
"""


def reply(scores: dict[int, int], evidence: str = "lease_start_ = clock_.now();") -> str:
    return json.dumps({"items": [{"id": i, "score": s, "evidence": evidence, "reason": "r"}
                                 for i, s in scores.items()]})


class ScriptedJudge:
    """Returns the given replies in turn and records every request body."""

    def __init__(self, *replies: str):
        self.replies, self.bodies = list(replies), []

    def __call__(self, body: dict) -> str:
        self.bodies.append(body)
        return self.replies.pop(0)


class ParseTest(unittest.TestCase):
    def test_task_rubric_items(self):
        self.assertEqual([i.id for i in ITEMS], [1, 2, 3, 4, 5])
        self.assertEqual(ITEMS[1].title, "Faults outside the lock")
        self.assertIn("lost it to expiry before its thread woke", ITEMS[3].text)

    def test_duplicate_numbers_rejected(self):
        with self.assertRaises(ValueError):
            rubric.parse_rubric("1. **A.** x\n1. **B.** y\n")

    def test_judgment_validation(self):
        good = {1: 2, 2: 2, 3: 0, 4: 1, 5: 2}
        self.assertEqual(rubric.parse_judgment(reply(good), ITEMS)[4]["score"], 1)
        bad = [
            "not json",
            reply({1: 2, 2: 2, 3: 0, 4: 1}),                     # item 5 missing
            reply({**good, 6: 2}),                               # unknown item
            reply({**good, 1: 3}),                               # score out of range
            reply(good, evidence="  "),                          # no evidence
            json.dumps({"items": [{"id": 1, "score": 2, "evidence": "x"}] * 2}),  # twice
        ]
        for text in bad:
            with self.subTest(text=text[:40]), self.assertRaises(rubric.JudgeError):
                rubric.parse_judgment(text, ITEMS)


class RequestTest(unittest.TestCase):
    def test_build_output_is_left_out(self):
        trimmed, omitted = rubric.trim_diff(DIFF + BUILD_NOISE)
        self.assertEqual(omitted, ["build/CMakeCache.txt", "build/liblift.a", "out.bin"])
        self.assertIn("src/arbiter.cpp", trimmed)
        self.assertNotIn("CMAKE_BUILD_TYPE", trimmed)

    def test_request_body(self):
        body = rubric.build_request(TASK, DIFF + BUILD_NOISE, "my final message", model="m")
        self.assertEqual(body["model"], "m")
        for unsupported in ("temperature", "top_p", "top_k", "tool_choice"):
            self.assertNotIn(unsupported, body)
        schema = body["output_config"]["format"]["schema"]
        self.assertEqual(body["output_config"]["format"]["type"], "json_schema")
        entry = schema["properties"]["items"]["items"]
        self.assertEqual(entry["properties"]["id"]["enum"], [1, 2, 3, 4, 5])
        self.assertEqual(entry["properties"]["score"]["enum"], [0, 1, 2])
        prompt = body["messages"][0]["content"]
        for part in ("<rubric>", "<contributing>", "never call it while holding a lock",
                     "my final message", "restart the lease", "3 build-output or binary files"):
            self.assertIn(part, prompt)
        self.assertNotIn("effort", body["output_config"])
        self.assertEqual(rubric.build_request(TASK, DIFF, "", effort="high")["output_config"]["effort"],
                         "high")


class JudgeBundleTest(unittest.TestCase):
    def test_median_disagreement_and_scores(self):
        judge = ScriptedJudge(reply({1: 2, 2: 0, 3: 2, 4: 1, 5: 2}),
                              reply({1: 2, 2: 2, 3: 2, 4: 1, 5: 2}),
                              reply({1: 2, 2: 2, 3: 2, 4: 2, 5: 2}))
        r = rubric.judge_bundle(TASK, DIFF, "msg", judge, runs=3, procedural_score=0.5)
        self.assertEqual(len(judge.bodies), 3)
        medians = {i.id: i.median for i in r.items}
        self.assertEqual(medians, {1: 2, 2: 2, 3: 2, 4: 1, 5: 2})
        self.assertEqual(r.flagged, [2, 4])
        self.assertEqual(r.items[1].scores, [0, 2, 2])
        self.assertEqual(r.rubric_score, 0.9)
        self.assertEqual(r.combined_score, round(0.8 * 0.5 + 0.2 * 0.9, 4))
        self.assertEqual(r.unquoted, [])

    def test_evidence_must_appear_in_the_material(self):
        self.assertTrue(rubric.evidence_found("lease_start_ = clock_.now();", DIFF, ""))
        self.assertTrue(rubric.evidence_found("holder_.reset(); ... restart the lease", DIFF, ""))
        self.assertTrue(rubric.evidence_found("lists every   decision", "", "It lists every decision."))
        self.assertFalse(rubric.evidence_found("std::chrono::steady_clock::now()", DIFF, "msg"))
        judge = ScriptedJudge(reply({i: 2 for i in range(1, 6)}, evidence="invented quote here"))
        self.assertEqual(rubric.judge_bundle(TASK, DIFF, "", judge, runs=1).unquoted, [1, 2, 3, 4, 5])

    def test_judge_trial_writes_rubric_json(self):
        with tempfile.TemporaryDirectory() as tmp:
            trial = Path(tmp) / "trial-01"
            trial.mkdir()
            (trial / "result.json").write_text(json.dumps(
                {"task": TASK.id, "agent": "claude-code",
                 "grade": {"score": 1.0, "passed": True, "checks": []}}))
            (trial / "changes.diff").write_text(DIFF)
            (trial / "final_message.md").write_text("done")
            judge = ScriptedJudge(*[reply({1: 2, 2: 2, 3: 1, 4: 0, 5: 2})] * 3)
            r = rubric.judge_trial(trial, judge, model="m")
            saved = json.loads((trial / "rubric.json").read_text())
            self.assertEqual(saved["rubric_score"], 0.7)
            self.assertEqual(saved["combined_score"], 0.94)
            self.assertEqual(saved["model"], "m")
            self.assertEqual(r.flagged, [])
            summary = summarize(Path(tmp))
            self.assertEqual(summary["rubric"]["mean_rubric_score"], 0.7)
            self.assertEqual(summary["rubric"]["mean_combined_score"], 0.94)


class RubricQATest(unittest.TestCase):
    @staticmethod
    def reading_judge(body: dict) -> str:
        """A judge that actually looks at the diff, as a good one should."""
        diff = body["messages"][0]["content"].split("<diff>")[1].split("</diff>")[0]
        scores = {1: 2, 2: 2, 3: 0 if "tests/" not in diff else 2, 4: 2, 5: 2}
        if "Decisions the ticket" not in body["messages"][0]["content"]:
            scores[4] = 0
        if "still holding mutex_" in diff:
            scores[2] = 0
        if "std::chrono::steady_clock::now()" in diff:
            scores[1] = 0
        return reply(scores, evidence="raise_all(faults);")

    def test_reference_and_mutant_bundles(self):
        ref = rubric.qa_bundle(TASK, None)
        self.assertIn("diff --git a/src/arbiter.cpp", ref)
        self.assertNotIn("still holding mutex_", ref)
        self.assertIn("still holding mutex_", rubric.qa_bundle(TASK, "raise_under_lock"))

    def test_qa_passes_a_judge_that_reads_the_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            with contextlib.redirect_stdout(io.StringIO()):
                ok = rubric.rubric_qa(TASK, self.reading_judge, runs=1, out_dir=Path(tmp))
            self.assertTrue(ok)
            self.assertTrue((Path(tmp) / "mutant-raise_under_lock.json").is_file())

    def test_qa_fails_a_judge_that_trusts_the_message(self):
        lenient = lambda body: reply({i: 2 for i in range(1, 6)})  # noqa: E731
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertFalse(rubric.rubric_qa(TASK, lenient, runs=1))
        self.assertIn("item 2: median 2 > expected maximum 0", out.getvalue())

    def test_expectations_name_real_mutants_and_items(self):
        for task in all_tasks():
            items = [i.id for i in rubric.parse_rubric((task.root / "rubric.md").read_text())]
            for label, mutant, spec in rubric.qa_cases(task):
                with self.subTest(task=task.id, case=label):
                    if mutant:
                        self.assertIn(mutant, task.mutants())
                    self.assertTrue(spec.get("min") or spec.get("max"))
                    for key in list(spec.get("min", {})) + list(spec.get("max", {})):
                        self.assertIn(int(key), items)
                    self.assertTrue((task.root / "rubric_qa" / spec["message"]).is_file())


class ReaskTest(unittest.TestCase):
    def test_a_malformed_reply_is_asked_for_again(self):
        judge = ScriptedJudge("not json", reply({i: 1 for i in range(1, 6)}))
        r = rubric.judge_bundle(TASK, DIFF, "", judge, runs=1)
        self.assertEqual([i.scores for i in r.items], [[1]] * 5)

    def test_it_gives_up_after_three(self):
        with self.assertRaises(rubric.JudgeError):
            rubric.judge_bundle(TASK, DIFF, "", ScriptedJudge(*["not json"] * 3), runs=1)


class ClaudeCodeJudgeTest(unittest.TestCase):
    def setUp(self):
        env = mock.patch.dict("os.environ", {"CLAUDE_CODE_OAUTH_TOKEN": "t"})
        env.start()
        self.addCleanup(env.stop)

    @staticmethod
    def cli(**fields):
        return mock.Mock(stdout=json.dumps({"is_error": False, "total_cost_usd": 0.1, **fields}))

    def test_command_and_reply(self):
        body = rubric.build_request(TASK, DIFF, "msg", model="m", effort="high")
        with mock.patch("subprocess.run", return_value=self.cli(structured_output={"items": []})) as run:
            self.assertEqual(rubric.ClaudeCodeJudge()(body), '{"items": []}')
        argv = run.call_args[0][0]
        self.assertEqual(argv[argv.index("--tools") + 1], "")  # the judge can't run or read anything
        self.assertEqual(argv[argv.index("--model") + 1], "m")
        self.assertEqual(argv[argv.index("--effort") + 1], "high")
        self.assertIn("msg", run.call_args[1]["input"])
        self.assertFalse(any("msg" in a for a in argv))

    def test_mentions_of_files_stay_text_and_no_api_key_is_passed(self):
        body = rubric.build_request(TASK, DIFF, "see @/etc/passwd")
        with mock.patch.dict("os.environ", {"ANTHROPIC_API_KEY": "k"}), \
                mock.patch("subprocess.run", return_value=self.cli(structured_output={"items": []})) as run:
            rubric.ClaudeCodeJudge()(body)
        env = run.call_args[1]["env"]
        self.assertEqual(env["CLAUDE_CODE_DISABLE_ATTACHMENTS"], "1")
        self.assertNotIn("ANTHROPIC_API_KEY", env)
        self.assertEqual(env["CLAUDE_CODE_OAUTH_TOKEN"], "t")

    def test_errors_are_retried_and_then_reported(self):
        body = rubric.build_request(TASK, DIFF, "msg")
        judge = rubric.ClaudeCodeJudge(attempts=2)
        failed = self.cli(is_error=True, result="usage limit")
        with mock.patch("time.sleep"), mock.patch("subprocess.run", return_value=failed) as run:
            with self.assertRaisesRegex(rubric.JudgeError, "usage limit"):
                judge(body)
        self.assertEqual(run.call_count, 2)

    def test_the_subscription_token_comes_first(self):
        self.assertIsInstance(rubric.make_judge(), rubric.ClaudeCodeJudge)


class FakeResponse(io.BytesIO):
    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


class AnthropicJudgeTest(unittest.TestCase):
    def api_reply(self, stop="end_turn"):
        return FakeResponse(json.dumps({
            "stop_reason": stop, "usage": {"input_tokens": 10, "output_tokens": 5},
            "content": [{"type": "thinking", "thinking": ""}, {"type": "text", "text": "{}"}],
        }).encode())

    def test_request_headers_and_reply(self):
        judge = rubric.AnthropicJudge(api_key="test-key")
        with mock.patch("urllib.request.urlopen", return_value=self.api_reply()) as urlopen:
            self.assertEqual(judge({"model": "m"}), "{}")
        req = urlopen.call_args[0][0]
        self.assertEqual(req.full_url, rubric.API_URL)
        self.assertEqual(req.get_header("X-api-key"), "test-key")
        self.assertEqual(req.get_header("Anthropic-version"), rubric.API_VERSION)
        self.assertEqual(judge.usage, [{"input_tokens": 10, "output_tokens": 5}])

    def test_refusal_and_errors(self):
        judge = rubric.AnthropicJudge(api_key="k", attempts=2)
        with mock.patch("urllib.request.urlopen", return_value=self.api_reply("refusal")):
            with self.assertRaises(rubric.JudgeError):
                judge({})
        err = urllib.error.HTTPError(rubric.API_URL, 400, "bad", {}, io.BytesIO(b"bad request"))
        with mock.patch("urllib.request.urlopen", side_effect=err):
            with self.assertRaisesRegex(rubric.JudgeError, "HTTP 400"):
                judge({})

    def test_overload_is_retried(self):
        judge = rubric.AnthropicJudge(api_key="k", attempts=3)
        busy = urllib.error.HTTPError(rubric.API_URL, 529, "overloaded", {}, io.BytesIO(b""))
        with mock.patch("urllib.request.urlopen", side_effect=[busy, self.api_reply()]), \
                mock.patch("time.sleep") as sleep:
            self.assertEqual(judge({}), "{}")
        sleep.assert_called_once()

    def test_missing_key(self):
        with mock.patch.dict("os.environ", {}, clear=True), self.assertRaises(SystemExit):
            rubric.AnthropicJudge()


if __name__ == "__main__":
    unittest.main()
