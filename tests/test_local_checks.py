"""Runner controls only: synthetic public trees and mocked child execution."""
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import Mock
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))

import check_authored_local as runner


class RunnerChecks(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.repo = self.base / 'authored_source'
        self.repo.mkdir()
        self.recipe = self.base / 'runner_recipe.py'
        self.recipe.write_text('# authored recipe\n')
        for name in runner.REQUIRED + tuple('tests/' + s for s in runner.SUITES):
            path = self.repo / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('# authored public fixture\n')
        (self.repo / 'runtime').mkdir()
        (self.repo / 'examples').mkdir()
        (self.repo / 'runtime/authored.c').write_text('/* authored */\n')
        fixture = self.repo / runner.FIXTURES
        fixture.mkdir(parents=True)
        (fixture / 'authored.txt').write_text('authored\n')
        (self.repo / 'tools/authored_dependency.py').write_text('# dependency\n')

    def capture(self, repo, roots):
        # A closed synthetic dependency graph, with no imports or real helpers.
        names = tuple(roots) + ('tools/authored_dependency.py',)
        return {'schema': 1, 'roots': list(roots),
                'sources': {n: runner.digest((repo / n).read_bytes()) for n in names}}

    def invoke(self, execute=None, **kwargs):
        return runner.run_checks(self.repo, capture=self.capture, execute=execute,
                                 recipe=self.recipe, **kwargs)

    @staticmethod
    def passing(argv, **kwargs):
        kwargs['stdout'].write(b'Ran 7 tests in 0.001s\n\nOK\n')
        return subprocess.CompletedProcess(argv, 0)

    def test_default_plan_has_complete_allowlist_and_never_executes_or_writes(self):
        child = Mock(side_effect=AssertionError('plan must not launch'))
        before = sorted(str(p) for p in self.base.rglob('*'))
        report = self.invoke(child)
        self.assertEqual(report['status'], 'NOT_RUN')
        self.assertFalse(report['original_execution'])
        self.assertEqual(report['selected_suites'], list(runner.SUITES))
        self.assertTrue(set(('test_record_clear_preparation.py',
                             'test_continuation_symbolic_contract.py',
                             'test_continuation_path_inventory.py')).issubset(runner.SUITES))
        self.assertTrue(all(r['status'] == 'NOT_RUN' for r in report['results']))
        self.assertEqual(before, sorted(str(p) for p in self.base.rglob('*')))
        child.assert_not_called()

    def test_only_fixed_suites_and_conservative_change_selection(self):
        for name in ('native_record_clear_test.exe', '../test_record_clear.py',
                     'test_native_exmem.py', '--run'):
            with self.assertRaises(runner.CheckError):
                runner.command(self.repo, name)
        for name in ('../private.json', 'tools/../../original.py',
                     'C:/Private/input', 'build/original.c',
                     'tests/Project-Ivalice-Private/input.py', 'tests/./x.py'):
            with self.assertRaises(runner.CheckError):
                runner.select_suites([name])
        self.assertEqual(runner.select_suites(['tools/unrecognized.py'])[0], list(runner.SUITES))
        self.assertEqual(runner.select_suites(['docs/ordinary.md'])[0], [])
        selected = 'test_record_clear_preparation.py'
        self.assertEqual(runner.select_suites(['tests/' + selected])[0], [selected])

    def test_authored_run_is_finite_bounded_logged_and_has_positive_count(self):
        child = Mock(side_effect=self.passing)
        out = self.base / 'attempt'
        report = self.invoke(child, authored_run=True, out=out)
        self.assertEqual(report['status'], 'PASS')
        self.assertEqual(child.call_count, len(runner.SUITES))
        for call, result in zip(child.call_args_list, report['results']):
            argv = call.args[0]
            self.assertEqual(argv[:6], [runner.sys.executable, '-B', '-I', '-m', 'unittest', 'discover'])
            self.assertIn(argv[-2], runner.SUITES)
            self.assertFalse(call.kwargs['shell'])
            self.assertEqual(call.kwargs['timeout'], 60)
            self.assertEqual(result['tests_run'], 7)
            self.assertEqual(result['log_sha256'], runner.digest((out / result['log']).read_bytes()))
        self.assertTrue((out / 'report.json').is_file())
        self.assertEqual(report['fingerprint'], report['final_fingerprint'])
        with self.assertRaises(runner.CheckError):
            self.invoke(child, authored_run=True, out=out)

    def test_failure_or_timeout_stops_all_later_checks_and_retains_log(self):
        for timed_out in (False, True):
            def fail(argv, **kwargs):
                kwargs['stdout'].write(b'authored failing diagnostic\n')
                if timed_out:
                    raise subprocess.TimeoutExpired(argv, kwargs['timeout'])
                return subprocess.CompletedProcess(argv, 9)
            child = Mock(side_effect=fail)
            out = self.base / ('timeout' if timed_out else 'failure')
            report = self.invoke(child, authored_run=True, out=out)
            self.assertEqual(report['status'], 'TIMEOUT' if timed_out else 'FAIL')
            self.assertEqual(child.call_count, 1)
            self.assertTrue(all(r['status'] == 'NOT_RUN' for r in report['results'][1:]))
            self.assertIn('authored failing', (out / report['results'][0]['log']).read_text())
            self.assertTrue((out / 'report.json').exists())

    def test_content_missing_extra_and_recipe_drift_reject_after_first_child(self):
        mutations = (
            lambda: (self.repo / 'tools/authored_dependency.py').write_text('# changed\n'),
            lambda: (self.repo / 'runtime/authored.c').unlink(),
            lambda: (self.repo / 'runtime/extra.c').write_text('/* extra */\n'),
            lambda: self.recipe.write_text('# changed recipe\n'),
        )
        for index, mutate in enumerate(mutations):
            # Restore a complete fresh authored baseline for each mutation.
            (self.repo / 'runtime/authored.c').write_text('/* authored */\n')
            (self.repo / 'runtime/extra.c').unlink(missing_ok=True)
            (self.repo / 'tools/authored_dependency.py').write_text('# dependency\n')
            self.recipe.write_text('# authored recipe\n')
            def drift(argv, **kwargs):
                mutate()
                return self.passing(argv, **kwargs)
            child = Mock(side_effect=drift)
            report = self.invoke(child, authored_run=True, out=self.base / ('drift' + str(index)))
            self.assertEqual(report['status'], 'FAIL')
            self.assertTrue(report['source_drift'])
            self.assertEqual(child.call_count, 1)
            self.assertTrue(all(r['status'] == 'NOT_RUN' for r in report['results'][1:]))

    def test_no_tests_and_unsafe_output_cannot_produce_pass(self):
        empty = Mock(return_value=subprocess.CompletedProcess([], 0))
        report = self.invoke(empty, authored_run=True, out=self.base / 'empty')
        self.assertEqual(report['status'], 'FAIL')
        self.assertIn('completion', report['results'][0]['reason'])
        for out in (None, self.repo / 'logs', self.base, self.base / 'PrivateLogs'):
            with self.assertRaises(runner.CheckError):
                self.invoke(empty, authored_run=True, out=out)

    def test_selected_test_never_reuses_old_pass_for_other_suites(self):
        child = Mock(side_effect=self.passing)
        suite = runner.SUITES[1]
        report = self.invoke(child, authored_run=True, out=self.base / 'selected',
                             changed=['tests/' + suite])
        self.assertEqual(report['status'], 'PASS')
        self.assertEqual(child.call_count, 1)
        self.assertEqual([r['suite'] for r in report['results'] if r['status'] == 'PASS'], [suite])
        self.assertTrue(all(r['status'] == 'NOT_RUN' for r in report['results'] if r['suite'] != suite))

    def test_incomplete_or_extra_closure_fields_reject_without_launch(self):
        for mutation in ('missing', 'extra', 'type'):
            def invalid(repo, roots):
                value = self.capture(repo, roots)
                if mutation == 'missing':
                    del value['sources'][roots[0]]
                elif mutation == 'extra':
                    value['unreviewed'] = True
                else:
                    value['schema'] = True
                return value
            child = Mock(side_effect=AssertionError('invalid inventory must not launch'))
            with self.assertRaises(runner.CheckError):
                runner.run_checks(self.repo, capture=invalid, execute=child, recipe=self.recipe)
            child.assert_not_called()

    def test_loaded_guard_remains_bound_to_its_exact_source_bytes(self):
        guard = self.repo / runner.GUARD
        guard.write_text('def capture(repo, roots):\n    return {"schema": 1, "roots": list(roots), "sources": {}}\n')
        capture = runner.load_capture(self.repo)
        self.assertEqual(capture(self.repo, ()), {'schema': 1, 'roots': [], 'sources': {}})
        guard.write_text('def capture(repo, roots):\n    raise AssertionError("changed code")\n')
        with self.assertRaises(runner.CheckError):
            capture(self.repo, ())

    def test_malformed_source_during_attempt_stops_and_retains_failed_report(self):
        broken = [False]
        def capture(repo, roots):
            if broken[0]:
                raise SyntaxError('authored malformed dependency')
            return self.capture(repo, roots)
        def mutate(argv, **kwargs):
            broken[0] = True
            return self.passing(argv, **kwargs)
        child = Mock(side_effect=mutate)
        out = self.base / 'syntax_failure'
        report = runner.run_checks(self.repo, authored_run=True, out=out,
                                   capture=capture, execute=child, recipe=self.recipe)
        self.assertEqual(report['status'], 'FAIL')
        self.assertTrue(report['source_drift'])
        self.assertEqual(child.call_count, 1)
        self.assertTrue((out / 'report.json').is_file())

    def install_guard(self):
        source = Path(runner.__file__).with_name('reference_source_guard.py')
        (self.repo / runner.GUARD).write_bytes(source.read_bytes())

    def test_adapted_guard_binds_test_imports_and_complete_real_recipe(self):
        self.install_guard()
        (self.repo / 'tools/check_authored_local.py').write_bytes(Path(runner.__file__).read_bytes())
        (self.repo / 'tests/entry.py').write_text('import sibling\nimport check_authored_local\n')
        (self.repo / 'tests/sibling.py').write_text('from authored_dependency import value\n')
        roots = ('tests/entry.py', runner.GUARD)
        capture = runner.load_capture(self.repo)
        result = capture(self.repo, roots)
        self.assertEqual(result['roots'], list(roots))
        for name in ('tests/entry.py', 'tests/sibling.py',
                     'tools/authored_dependency.py', 'tools/check_authored_local.py', runner.GUARD):
            self.assertEqual(result['sources'][name], runner.digest((self.repo / name).read_bytes()))
        (self.repo / 'tests/sibling.py').write_text('from .sibling import value\n')
        with self.assertRaises(ValueError):
            capture(self.repo, roots)

    def test_fixed_checker_loader_is_explicit_and_other_loaders_reject(self):
        self.install_guard()
        loader = ("import importlib.util\nfrom pathlib import Path\n"
                  "spec = importlib.util.spec_from_file_location('record_check', Path(__file__).with_name('check_record_clear.py'))\n"
                  'checker = importlib.util.module_from_spec(spec)\n'
                  'spec.loader.exec_module(checker)\n')
        source = self.repo / 'tests/test_record_clear.py'
        source.write_text(loader)
        target = self.repo / 'tests/check_record_clear.py'
        target.write_text('# authored fixed dependency\n')
        capture = runner.load_capture(self.repo)
        roots = ('tests/test_record_clear.py',)
        result = capture(self.repo, roots)
        self.assertEqual(result['sources'][target.relative_to(self.repo).as_posix()],
                         runner.digest(target.read_bytes()))
        for extra in ("exec('bad')\n", 'import runpy\n', 'from .other import value\n'):
            source.write_text(loader + extra)
            with self.assertRaises(ValueError):
                capture(self.repo, roots)
        source.write_text(loader.replace('check_record_clear.py', 'other.py'))
        with self.assertRaises(runner.CheckError):
            capture(self.repo, roots)

    def test_graphics_example_and_bound_case_document_drift_stop(self):
        for index, name in enumerate(('examples/color_card.c', 'tests/RECORD_CLEAR_CASES.md')):
            target = self.repo / name
            target.write_text('authored support baseline\n')
            def mutate(argv, **kwargs):
                target.write_text('authored support changed\n')
                return self.passing(argv, **kwargs)
            child = Mock(side_effect=mutate)
            report = self.invoke(child, authored_run=True, out=self.base / ('support' + str(index)))
            self.assertEqual(report['status'], 'FAIL')
            self.assertTrue(report['source_drift'])
            self.assertEqual(child.call_count, 1)
        self.assertEqual(runner.select_suites(['examples/color_card.c'])[0], list(runner.SUITES))
        self.assertEqual(runner.select_suites(['tests/RECORD_CLEAR_CASES.md'])[0], list(runner.SUITES))

    def test_integrated_allowlist_has_only_eight_explicit_suites(self):
        self.assertEqual(len(runner.SUITES), 8)
        self.assertIn('test_native_record_clear.py', runner.SUITES)
        self.assertIn('test_local_checks.py', runner.SUITES)

    def test_fixed_loader_rejects_shared_compound_and_multiline_layouts(self):
        self.install_guard()
        loader = ("import importlib.util\nfrom pathlib import Path\n"
                  "spec = importlib.util.spec_from_file_location('record_check', Path(__file__).with_name('check_record_clear.py'))\n"
                  'checker = importlib.util.module_from_spec(spec)\n'
                  'spec.loader.exec_module(checker)\n')
        source = self.repo / 'tests/test_record_clear.py'
        (self.repo / 'tests/check_record_clear.py').write_text('# fixed authored dependency\n')
        hidden = self.repo / 'tools/authored_unlisted.py'
        hidden.write_text('# independent authored dependency\n')
        capture = runner.load_capture(self.repo)
        roots = ('tests/test_record_clear.py',)
        cases = (
            loader.replace('import importlib.util', 'import importlib.util; import authored_unlisted'),
            loader.replace('import importlib.util', 'import importlib.util; import runpy'),
            loader.replace('import importlib.util', 'if True: import importlib.util'),
            loader.replace('spec = importlib.util.spec_from_file_location(',
                           'spec = (\nimportlib.util.spec_from_file_location(').replace(
                               "with_name('check_record_clear.py'))\n", "with_name('check_record_clear.py'))\n)\n"),
        )
        for text in cases:
            source.write_text(text)
            with self.assertRaisesRegex(runner.CheckError, 'physical line'):
                capture(self.repo, roots)
        # A separate import is preserved and bound; a Unicode trailing comment
        # containing a semicolon is still a comment, not executable source.
        source.write_text(loader.replace('import importlib.util\n',
                          'import importlib.util # caf\u00e9; import runpy\n') + 'import authored_unlisted\n',
                          encoding='utf-8')
        before = capture(self.repo, roots)
        self.assertEqual(before['sources']['tools/authored_unlisted.py'], runner.digest(hidden.read_bytes()))
        hidden.write_text('# changed independent dependency\n')
        self.assertNotEqual(before, capture(self.repo, roots))
        # The runner's nested exec has the same own-line restriction.
        recipe = (self.repo / 'tools/check_authored_local.py')
        real = Path(runner.__file__).read_text(encoding='utf-8')
        recipe.write_text(real.replace("    exec(compile(before, str(path), 'exec'), module.__dict__)",
                                       "    exec(compile(before, str(path), 'exec'), module.__dict__); import authored_unlisted"),
                          encoding='utf-8')
        with self.assertRaisesRegex(runner.CheckError, 'physical line'):
            capture(self.repo, ('tools/check_authored_local.py',))

    def test_stale_zero_failed_duplicate_or_nonfinal_summaries_cannot_pass(self):
        good = 'Ran 7 tests in 0.001s\n\nOK\n'
        bad = (
            good + 'Ran 0 tests in 0.001s\n\nOK\n',
            good + 'Ran 2 tests in 0.001s\n\nFAILED (failures=1)\n',
            good + good,
            'OK\n' + good,
            'FAILED (failures=1)\n' + good,
            'Ran 7 tests in 0.001s\n\nFAILED (failures=1)\nOK\n',
            good + 'trailing nonfinal diagnostic\n',
            'Ran five tests in 0.001s\n\nOK\n',
            'Ran 0 tests in 0.001s\n\nOK\n',
        )
        for index, text in enumerate(bad):
            def fake(argv, **kwargs):
                kwargs['stdout'].write(text.encode('utf-8'))
                return subprocess.CompletedProcess(argv, 0)
            child = Mock(side_effect=fake)
            report = self.invoke(child, authored_run=True, out=self.base / ('summary' + str(index)))
            self.assertEqual(report['status'], 'FAIL')
            self.assertEqual(child.call_count, 1)
            self.assertNotIn('tests_run', report['results'][0])
            self.assertTrue(all(r['status'] == 'NOT_RUN' for r in report['results'][1:]))

    def test_exit_codes_require_integer_type_including_injected_zero_values(self):
        for index, code in enumerate((False, True, 0.0, '0', None)):
            def fake(argv, **kwargs):
                self.passing(argv, **kwargs)
                return subprocess.CompletedProcess(argv, code)
            child = Mock(side_effect=fake)
            report = self.invoke(child, authored_run=True, out=self.base / ('typed' + str(index)))
            self.assertEqual(report['status'], 'FAIL')
            self.assertIn('integer', report['results'][0]['reason'])
            self.assertEqual(child.call_count, 1)
            self.assertNotIn('exit_code', report['results'][0])
        missing = Mock(return_value=object())
        report = self.invoke(missing, authored_run=True, out=self.base / 'missing-exit-code')
        self.assertEqual(report['status'], 'FAIL')
        self.assertIn('integer', report['results'][0]['reason'])

    def test_final_summary_positive_count_singular_crlf_and_skips(self):
        cases = (('Ran 1 test in 0.001s\n\nOK\n', 1),
                 ('authored diagnostics\r\nRan 12 tests in 2.001s\r\n\r\nOK (skipped=1)\r\n', 12))
        for text, count in cases:
            self.assertEqual(runner.unittest_count(text), count)
        def one(argv, **kwargs):
            kwargs['stdout'].write(cases[0][0].encode())
            return subprocess.CompletedProcess(argv, 0)
        report = self.invoke(Mock(side_effect=one), authored_run=True, out=self.base / 'one-test',
                             changed=['tests/' + runner.SUITES[0]])
        self.assertEqual(report['status'], 'PASS')
        self.assertEqual(report['results'][0]['tests_run'], 1)


if __name__ == '__main__':
    unittest.main()
