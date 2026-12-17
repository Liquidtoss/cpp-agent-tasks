"""docs/eval-map.md must only rely on paths that exist, and must name the real commands."""
import re
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
EVAL_MAP = REPO_ROOT / "docs" / "eval-map.md"
SECTION = "## Paths this map relies on"


def listed_paths(text: str) -> list[str]:
    """Backticked paths in the "Paths this map relies on" bullet list."""
    if SECTION not in text:
        return []
    body = text.split(SECTION, 1)[1].split("\n## ", 1)[0]
    return re.findall(r"^- `([^`]+)`", body, flags=re.MULTILINE)


def missing_paths(text: str, root: Path) -> list[str]:
    return [p for p in listed_paths(text) if not (root / p).exists()]


class EvalMapTest(unittest.TestCase):
    def setUp(self):
        self.text = EVAL_MAP.read_text()

    def test_lists_paths(self):
        self.assertGreaterEqual(len(listed_paths(self.text)), 5)

    def test_every_listed_path_exists(self):
        self.assertEqual(missing_paths(self.text, REPO_ROOT), [])

    def test_missing_path_is_caught(self):
        # Negative control: a fabricated path must be reported.
        bad = self.text + "\n- `harness/does_not_exist.py`\n"
        self.assertEqual(missing_paths(bad, REPO_ROOT), ["harness/does_not_exist.py"])

    def test_no_section_lists_nothing(self):
        self.assertEqual(listed_paths("# Empty\n"), [])

    def test_names_the_test_commands(self):
        self.assertIn("python -m unittest discover -s tests -t .", self.text)
        self.assertIn("python -m harness validate --runs 1 --backend local", self.text)

    def test_representative_task_exists(self):
        self.assertIn("arbiter-stuck-owner", self.text)
        self.assertTrue((REPO_ROOT / "tasks" / "arbiter-stuck-owner" / "task.toml").is_file())

    def test_trial_layout_names_grader_copies(self):
        # The grader's copy must be named so ingestion can skip it.
        self.assertIn("grade/workspace/", self.text)
        self.assertIn("grade/out/", self.text)

    def test_published_layout_uses_dest_folder(self):
        # Negative control: the old request-only layout must not come back.
        self.assertNotIn("<request>/<task>/<agent>-<model>/trial-NN/", self.text)
        self.assertIn("<UTC stamp>-<request>-<sha7>", self.text)
        self.assertIn("<UTC stamp>-<request>-run<RUN_ID>", self.text)

    def test_one_ingestion_input_list(self):
        # The design names every ingestion input once, and grader.stdout as the grader output.
        point = [l for l in self.text.splitlines() if l.startswith("2. **Inputs are trial folders")]
        self.assertEqual(len(point), 1)
        for name in ("result.json", "transcript.jsonl", "final_message.md",
                     "changes.diff", "workspace/", "grade/grader.stdout"):
            self.assertIn(name, point[0])
        # Negative control: the old contradictory sentence must not come back.
        self.assertNotIn("and `changes.diff` only", self.text)
        self.assertNotIn("beside nothing it read", self.text)


    def test_published_trials_have_no_workspace(self):
        # Published trials drop workspace/ (agent-runs.yml), so the map must say so.
        self.assertIn("`workspace/` and `grade/workspace/` are absent from published trials", self.text)
        point = [l for l in self.text.splitlines() if l.startswith("2. **Inputs are trial folders")][0]
        self.assertIn("`workspace/` when present (optional", point)
        self.assertIn("workspace_missing_reason", point)
        self.assertIn("not as an infrastructure failure", point)
        # The claim must match the workflow it cites.
        wf = (REPO_ROOT / ".github" / "workflows" / "agent-runs.yml").read_text()
        self.assertIn("!trials/**/workspace/**", wf)
        # Negative control: workspace/ must not be listed as a required input.
        self.assertNotIn("the agent's `workspace/`, and", self.text)


if __name__ == "__main__":
    unittest.main()
