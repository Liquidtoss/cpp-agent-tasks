"""Offline tests for cloud_runner. A local bare repository stands in for GitHub.

    python3 -I -m unittest discover -s automation -t automation -v
"""
import json, shutil, subprocess, sys, tempfile, unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import cloud_runner as cr  # noqa: E402


def sh(cwd, *args):
    return subprocess.run(args, cwd=cwd, check=True, capture_output=True, text=True).stdout.strip()


class Clock:
    def __init__(self):
        self.t = 1_800_000_000.0

    def __call__(self):
        return self.t


class Fixture(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp, True)
        g = ['-c', 'user.name=t', '-c', 'user.email=t@t']
        origin = self.tmp / 'origin.git'
        sh(self.tmp, 'git', 'init', '-q', '--bare', str(origin))
        # benchmark main
        self.repo = self.tmp / 'repo'
        sh(self.tmp, 'git', 'init', '-q', '-b', 'main', str(self.repo))
        (self.repo / 'tests').mkdir()
        (self.repo / 'tests' / 'test_x.py').write_text('x = 1\n')
        (self.repo / 'run-request.toml').write_text('request = "x"\n')
        (self.repo / '.gitignore').write_text('build/\n')
        sh(self.repo, 'git', 'add', '-A')
        sh(self.repo, 'git', *g, 'commit', '-qm', 'main')
        sh(self.repo, 'git', 'remote', 'add', 'origin', str(origin))
        sh(self.repo, 'git', 'push', '-q', 'origin', 'main', 'main:refs/heads/claude/automation-work')
        sh(self.repo, 'git', 'fetch', '-q', 'origin')
        # state branch
        self.state = self.tmp / 'state'
        sh(self.tmp, 'git', 'init', '-q', '-b', 'claude/automation-state', str(self.state))
        (self.state / 'controller').mkdir()
        shutil.copy(HERE / 'cloud_runner.py', self.state / 'controller')
        shutil.copy(HERE / 'policy.json', self.state)
        plan = [['one', 'architecture', 'first goal'], ['two', 'privacy', 'second goal']]
        (self.state / 'plan.json').write_text(json.dumps(plan))
        cr.ROOT = self.state
        cr.WORK = self.tmp / 'work'
        cr.init(self.repo, 'origin/main')
        sh(self.state, 'git', 'add', '-A')
        sh(self.state, 'git', *g, 'commit', '-qm', 'init')
        sh(self.state, 'git', 'remote', 'add', 'origin', str(origin))
        sh(self.state, 'git', 'push', '-q', 'origin', 'HEAD:refs/heads/claude/automation-state')
        sh(self.state, 'git', 'config', 'user.name', 't')
        sh(self.state, 'git', 'config', 'user.email', 't@t')
        self.clock = Clock()
        self.exit = 0
        self.tests_run = 0

    def fake_test(self, commit, c):
        self.tests_run += 1
        return self.exit, 'Ran 1 test\nOK ' + commit[:7]

    def job(self):
        return cr.Job(test=self.fake_test, now=self.clock)

    def review_file(self, verdict='APPROVED', findings=()):
        p = self.tmp / ('review-' + verdict + '.json')
        p.write_text(json.dumps(dict(summary='looked', verdict=verdict, evidence=['controller/x.py:1 read'],
                                     findings=list(findings))))
        return str(p)

    def implement(self, session='A', name='new.py'):
        out = self.job().begin(session, self.repo)
        self.assertEqual(out['action'], 'implement', out)
        (cr.WORK / name).write_text('print(1)\n')
        return self.job().finish(session)

    def review(self, session, verdict='APPROVED', findings=()):
        out = self.job().begin(session, self.repo)
        self.assertIn(out['action'], ('review', 'integration'), out)
        return self.job().finish(session, self.review_file(verdict, findings))


class Workflow(Fixture):
    def test_full_phase_needs_test_and_two_independent_approvals(self):
        out = self.implement('A')
        self.assertEqual(out['stage'], 'review')
        self.clock.t += 3600
        self.assertEqual(self.review('B')['stage'], 'integration')
        self.clock.t += 3600
        out = self.review('C')
        self.assertEqual(out['stage'], 'implement')
        self.assertEqual(out['phase'], 'two')
        s = self.job().s
        self.assertEqual([a['phase'] for a in s['approved']], ['one'])
        self.assertEqual(s['base_commit'], s['work_commit'])
        self.assertEqual(self.tests_run, 3)  # baseline, test, retest
        remote = sh(self.repo, 'git', 'ls-remote', 'origin', 'claude/automation-work').split()[0]
        self.assertEqual(remote, s['work_commit'])
        self.assertTrue((self.state / 'STATUS.md').read_text().startswith('# Automation status'))

    def test_author_cannot_review_own_work(self):
        self.implement('A')
        self.clock.t += 3600
        out = self.job().begin('A', self.repo)
        self.assertEqual(out['action'], 'idle')
        self.assertIn('already took part', out['reason'])

    def test_same_reviewer_cannot_approve_twice(self):
        self.implement('A')
        self.clock.t += 3600
        self.review('B')
        self.clock.t += 3600
        out = self.job().begin('B', self.repo)
        self.assertEqual(out['action'], 'idle')

    def test_changes_requested_returns_to_implement_with_findings(self):
        self.implement('A')
        self.clock.t += 3600
        out = self.review('B', 'CHANGES_REQUESTED', ['missing negative control'])
        self.assertEqual(out['stage'], 'implement')
        s = self.job().s
        self.assertEqual(s['repairs'], 1)
        self.assertIn('missing negative control', s['note'])

    def test_blocked_review_stops_progress(self):
        self.implement('A')
        self.clock.t += 3600
        self.assertEqual(self.review('B', 'BLOCKED', ['no evidence'])['stage'], 'blocked')
        self.assertEqual(self.job().begin('C', self.repo)['reason'], 'blocked')

    def test_approval_with_findings_is_rejected(self):
        self.implement('A')
        self.clock.t += 3600
        self.job().begin('B', self.repo)
        out = self.job().finish('B', self.review_file('APPROVED', ['but broken']))
        s = self.job().s
        self.assertEqual(s['stage'], 'review')
        self.assertEqual(s['errors'], 1)
        self.assertIn('conflict', s['error'])

    def test_failing_tests_send_feedback(self):
        self.job().begin('A', self.repo)
        self.exit = 1
        (cr.WORK / 'new.py').write_text('x\n')
        out = self.job().finish('A')
        self.assertEqual(out['stage'], 'implement')
        self.assertIn('Failing offline tests', self.job().s['note'])

    def test_baseline_failure_blocks(self):
        self.exit = 1
        out = self.job().begin('A', self.repo)
        self.assertEqual(out, dict(action='idle', reason='blocked'))

    def test_no_edits_is_not_progress(self):
        self.job().begin('A', self.repo)
        self.assertEqual(self.job().finish('A')['stage'], 'implement')
        self.assertEqual(self.job().s['repairs'], 1)

    def test_protected_path_edit_is_refused_and_not_pushed(self):
        self.job().begin('A', self.repo)
        (cr.WORK / 'run-request.toml').write_text('request = "paid"\n')
        self.job().finish('A')
        s = self.job().s
        self.assertEqual(s['stage'], 'implement')
        self.assertIn('Protected path', s['error'])
        remote = sh(self.repo, 'git', 'ls-remote', 'origin', 'claude/automation-work').split()[0]
        self.assertEqual(remote, s['commit'])

    def test_reviewer_edit_discards_review(self):
        self.implement('A')
        self.clock.t += 3600
        self.job().begin('B', self.repo)
        (cr.WORK / 'sneaky.py').write_text('x\n')
        self.job().finish('B', self.review_file())
        s = self.job().s
        self.assertEqual(s['stage'], 'review')
        self.assertEqual(len(s['checks']), 1)


class Safety(Fixture):
    def test_lease_prevents_overlap(self):
        self.job().begin('A', self.repo)
        self.clock.t += 600
        out = self.job().begin('B', self.repo)
        self.assertEqual(out['reason'], 'another run holds the lease')

    def test_interrupted_run_keeps_reservation_and_cools_down(self):
        self.job().begin('A', self.repo)
        self.clock.t += 3600
        out = self.job().begin('B', self.repo)
        self.assertIn('recovered', out['reason'])
        s = self.job().s
        self.assertEqual((s['errors'], len(s['ledger']), s['inflight']), (1, 1, None))
        self.assertGreater(s['wait'], self.clock.t)
        self.assertEqual(self.job().begin('B', self.repo)['reason'][:8], 'cooldown')
        self.clock.t += 2 * 3600
        self.assertEqual(self.job().begin('B', self.repo)['action'], 'implement')

    def test_three_errors_block(self):
        for _ in range(3):
            self.job().begin('A', self.repo)
            self.clock.t += 6 * 3600
            self.job().begin('B', self.repo)
            self.clock.t += 7 * 3600
        self.assertEqual(self.job().s['stage'], 'blocked')

    def test_quota_holds_model_steps(self):
        s = self.job().s
        s['ledger'] = [dict(id=str(i), at=self.clock.t - 60, phase=0, role='implement', usd=0.1,
                            tokens=10, estimated=False) for i in range(6)]
        cr.save(self.state / 'state.json', s)
        out = self.job().begin('A', self.repo)
        self.assertEqual(out['reason'], '5h calls allowance held')
        self.assertEqual(cr.hold_until(self.job().c, s['ledger'], self.clock.t), self.clock.t - 60 + 18000)
        self.assertIn('held: 5h calls allowance held until about', (self.state / 'STATUS.md').read_text())

    def test_frozen_policy_cannot_change(self):
        p = self.state / 'policy.json'
        c = json.loads(p.read_text())
        c['max_calls_7d'] = 999
        p.write_text(json.dumps(c))
        with self.assertRaises(cr.Stop):
            self.job()

    def test_race_on_state_push_is_refused(self):
        other = self.tmp / 'other'
        sh(self.tmp, 'git', 'clone', '-q', '-b', 'claude/automation-state',
           str(self.tmp / 'origin.git'), str(other))
        (other / 'STATUS.md').write_text('newer\n')
        sh(other, 'git', 'add', '-A')
        sh(other, 'git', '-c', 'user.name=t', '-c', 'user.email=t@t', 'commit', '-qm', 'other run')
        sh(other, 'git', 'push', '-q', 'origin', 'HEAD:claude/automation-state')
        with self.assertRaises(cr.Stop):
            self.job().begin('A', self.repo)

    def test_finish_without_lease_is_refused(self):
        with self.assertRaises(cr.Stop):
            self.job().finish('Z')

    def test_paused_is_idle(self):
        j = self.job()
        j.s['paused'] = True
        j.save()
        self.assertEqual(self.job().begin('A', self.repo)['reason'], 'paused')

    def test_reported_usage_replaces_reservation(self):
        self.job().begin('A', self.repo)
        (cr.WORK / 'new.py').write_text('x\n')
        usage = json.dumps({'usage': {'cost_usd': 0.99, 'input_tokens': 35, 'output_tokens': 8779,
                                      'cache_read_tokens': 1314068, 'cache_write_tokens': 67351}})
        self.job().finish('A', usage=usage)
        row = self.job().s['ledger'][0]
        self.assertEqual((row['usd'], row['tokens'], row['cache_read_tokens'], row['estimated']),
                         (0.99, 76165, 1314068, False))

    def test_malformed_usage_keeps_reservation(self):
        self.job().begin('A', self.repo)
        (cr.WORK / 'new.py').write_text('x\n')
        self.job().finish('A', usage='{"cost_usd": -1}')
        row = self.job().s['ledger'][0]
        self.assertEqual((row['usd'], row['tokens'], row['estimated']), (1.25, 60000, True))

    def test_redaction(self):
        text = cr.redact('key sk-ant-api03-abcdefghijklmnop token ghp_' + 'a' * 36 + ' ok')
        self.assertNotIn('sk-ant', text)
        self.assertNotIn('ghp_', text)
        self.assertIn('ok', text)

    def test_protected_patterns(self):
        pats = json.loads((HERE / 'policy.json').read_text())['protected']
        for path in ('tasks/arbiter-stuck-owner/hidden/grade.sh', 'run-request.toml', '.github/workflows/x.yml',
                     'results/a.json', 'tasks/x/FAILURES.md', 'docs/plan.md'):
            self.assertTrue(cr.protected(path, pats), path)
        for path in ('docs/eval-map.md', 'harness/ingest.py', 'tests/test_ingest.py'):
            self.assertFalse(cr.protected(path, pats), path)

    def test_policy_requires_non_main_branches(self):
        c = json.loads((HERE / 'policy.json').read_text())
        c['work_branch'] = 'main'
        with self.assertRaises(cr.Stop):
            cr.validate_policy(c)


if __name__ == '__main__':
    unittest.main()
