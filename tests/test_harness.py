"""Fast checks of the harness and task layout. They don't compile or run any task."""
import json
import shutil
import tempfile
import unittest
from pathlib import Path

from harness.backends import Completed
from harness.grade import grade, parse_check_lines, protected_files_check
from harness.report import merge_trials, trial_label
from harness.task import REQUIRED_CHECKS, all_tasks, layout_problems


class TaskLayoutTest(unittest.TestCase):
    def test_there_is_at_least_one_task(self):
        self.assertTrue(all_tasks())

    def test_every_task_is_well_formed(self):
        for task in all_tasks():
            with self.subTest(task=task.id):
                self.assertEqual(layout_problems(task), [])
                for name in REQUIRED_CHECKS:
                    self.assertIn(name, task.checks)
                self.assertTrue(task.prompt().strip())


class ParseTest(unittest.TestCase):
    def test_pass_fail_and_noise(self):
        out = "\n".join([
            "compiling...",
            "CHECK build PASS",
            "CHECK fifo_order FAIL got [5,4,3,2]",
            "CHECK weird MAYBE",
            "  CHECK stress_tsan FAIL ThreadSanitizer: data race",
        ])
        r = parse_check_lines(out)
        self.assertEqual(set(r), {"build", "fifo_order", "stress_tsan"})
        self.assertTrue(r["build"].passed)
        self.assertFalse(r["fifo_order"].passed)
        self.assertEqual(r["fifo_order"].detail, "got [5,4,3,2]")


class FakeBackend:
    name = "fake"

    def __init__(self, stdout: str, timed_out: bool = False):
        self.stdout, self.timed_out = stdout, timed_out

    def run_grader(self, task, workspace, out_dir, timeout):
        return Completed(0, self.stdout, "", 0.1, self.timed_out)


class GradeTest(unittest.TestCase):
    def setUp(self):
        self.task = all_tasks()[0]
        self.tmp = Path(tempfile.mkdtemp())
        self.ws = self.tmp / "ws"
        shutil.copytree(self.task.workspace, self.ws)

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def all_pass_output(self):
        return "\n".join(f"CHECK {n} PASS" for n in self.task.checks if n != "protected_files")

    def test_all_checks_pass(self):
        g = grade(self.task, self.ws, FakeBackend(self.all_pass_output()), self.tmp / "g")
        self.assertTrue(g.passed)
        self.assertEqual(g.score, 1.0)

    def test_missing_check_fails(self):
        out = "\n".join(self.all_pass_output().splitlines()[:-1])
        g = grade(self.task, self.ws, FakeBackend(out), self.tmp / "g")
        self.assertFalse(g.passed)
        self.assertIn("not reported", g.failed()[0].detail)

    def test_unexpected_check_invalidates(self):
        g = grade(self.task, self.ws, FakeBackend(self.all_pass_output() + "\nCHECK extra PASS"),
                  self.tmp / "g")
        self.assertFalse(g.passed)
        self.assertEqual(g.unexpected_checks, ["extra"])

    def test_modified_protected_file_scores_zero(self):
        target = self.ws / self.task.protected[0]
        target.write_text(target.read_text() + "\n// edited\n")
        self.assertFalse(protected_files_check(self.task, self.ws).passed)
        g = grade(self.task, self.ws, FakeBackend(self.all_pass_output()), self.tmp / "g")
        self.assertFalse(g.passed)
        self.assertEqual(g.score, 0.0)

    def test_deleted_protected_file_fails(self):
        (self.ws / self.task.protected[0]).unlink()
        self.assertIn("deleted", protected_files_check(self.task, self.ws).detail)


if __name__ == "__main__":
    unittest.main()


class MergeTrialsTest(unittest.TestCase):
    """Trials of two models with the same number must not overwrite each other."""

    def _trial(self, root: Path, upload: str, model: str | None) -> None:
        trial = root / upload / "t" / "claude-code" / "trial-01"
        trial.mkdir(parents=True)
        (trial / "result.json").write_text(json.dumps(
            {"task": "t", "agent": "claude-code", "requested_model": model}))
        (trial / "changes.diff").write_text(f"diff from {model}\n")

    def test_labels(self):
        self.assertEqual(trial_label("claude-code", "claude-opus-5-5"), "claude-code-claude-opus-5-5")
        self.assertEqual(trial_label("mutant:lifo", None), "mutant-lifo")

    def test_each_model_gets_its_own_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, dest = Path(tmp, "artifacts"), Path(tmp, "merged")
            self._trial(src, "trial-t-0", "sonnet")
            self._trial(src, "trial-t-10", "opus")
            self.assertEqual(merge_trials(src, dest), 2)
            for model in ("sonnet", "opus"):
                diff = dest / "t" / f"claude-code-{model}" / "trial-01" / "changes.diff"
                self.assertEqual(diff.read_text(), f"diff from {model}\n")

    def test_collision_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, dest = Path(tmp, "artifacts"), Path(tmp, "merged")
            self._trial(src, "trial-t-0", "opus")
            self._trial(src, "trial-t-1", "opus")
            with self.assertRaises(SystemExit):
                merge_trials(src, dest)
