"""Authored encodings only: bounded caller analysis is not game execution."""
from pathlib import Path
import contextlib
import io
import struct
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from inspect_arm9_callers import classify, inspect_window, encoding_observations
import inspect_arm9_callers as callers


class CallerClueTests(unittest.TestCase):
    def test_branch_target_and_condition(self):
        self.assertEqual(classify(0xEB000002, 0x1000)['target'], 0x1010)
        row = classify(0x1BFFFFFC, 0x1000)
        self.assertEqual(row['target'], 0xff8)
        self.assertEqual(row['condition'], 'ne')
        self.assertEqual(classify(0xFA000000, 0)['category'], 'unclassified')

    def test_stack_save_and_return_clues(self):
        self.assertTrue(classify(0xE92D4010, 0)['save_lr_stack_like'])
        self.assertTrue(classify(0xE8BD8010, 0)['return_like'])
        self.assertTrue(classify(0xE12FFF1E, 0)['return_like'])
        self.assertEqual(classify(0xE12FFF33, 0)['category'], 'indirect_call')
        self.assertEqual(classify(0xE10F0000, 0)['category'], 'unclassified')

    def test_literal_and_flag_dependencies(self):
        self.assertEqual(classify(0xE59F0004, 0x1000)['literal_address'], 0x100c)
        self.assertEqual(classify(0xE51F0004, 0x1000)['literal_address'], 0x1004)
        self.assertTrue(classify(0xE3500000, 0)['changes_flags'])
        self.assertEqual(classify(0xEE010F10, 0)['category'], 'coprocessor')

    def test_local_call_and_return_is_only_hypothesis(self):
        blob = struct.pack('<4I', 0xE92D4010, 0xEB000001, 0xE8BD8010, 0xE1A00000)
        result = inspect_window(blob, 0x1000, 0x1004, 0x1010)
        self.assertTrue(result['hypothesis_reaches_site'])
        self.assertTrue(result['leaf_call_reached'])
        self.assertEqual([e['kind'] for e in result['exits']], ['return_like'])
        self.assertIn('unproven', result['ownership'])

    def test_missing_entry_and_window_exit_stay_unresolved(self):
        blob = struct.pack('<2I', 0xE92D4010, 0xE1A00000)
        result = inspect_window(blob, 0x1000, 0x1004, 0x2000)
        self.assertEqual(result['exits'][0]['kind'], 'window_boundary')
        result = inspect_window(struct.pack('<I', 0xE1A00000), 0x1000, 0x1000, 0x2000)
        self.assertIsNone(result['hypothesized_entry'])
        self.assertFalse(result['hypothesis_reaches_site'])

    def test_whole_window_clues_are_not_reachable_dependencies(self):
        blob = struct.pack('<4I', 0xE24DD008, 0xE58D0000, 0xEB000000, 0xE12FFF1E)
        window = inspect_window(blob, 0x1000, 0x1008, 0x1010)
        self.assertEqual(window['reachable_categories'], [])
        summary = encoding_observations([window])
        self.assertEqual(summary['window_observations']['windows_with_stack_access'], 1)
        self.assertEqual(summary['window_observations']['windows_with_prior_stack_adjustment'], 1)
        self.assertEqual(summary['window_observations']['windows_with_following_return_like'], 1)
        self.assertIn('unassessed', summary['entry_rooted_counts'])


class PrivatePathTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='ivalice-callers-paths-')
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.repo = self.root / 'repository'
        self.private = self.root / 'private'
        self.repo.mkdir()
        self.private.mkdir()
        # Dummy files only; no real ROM or evidence paths are used.
        self.candidate = self.private / 'candidate.json'
        self.rom = self.private / 'dummy.bin'
        self.report = self.private / 'windows.json'
        self.candidate.write_text('{}', encoding='utf-8')
        self.rom.write_bytes(b'dummy, not a ROM')
        self.report.write_text('[]', encoding='utf-8')
        self.out = self.private / 'new-output'

    def arguments(self, **overrides):
        paths = {'private-root': self.root, 'public-repo': self.repo,
                 'candidate': self.candidate, 'rom': self.rom, 'out': self.out}
        paths.update(overrides)
        return ['inspect_arm9_callers.py'] + [part for key, path in paths.items()
                                            for part in ('--' + key, str(path))]

    def assert_rejected_before_data_access(self, args):
        with mock.patch.object(sys, 'argv', args), \
                mock.patch.object(callers, 'digest') as digest, \
                mock.patch.object(Path, 'read_text', side_effect=AssertionError('Unexpected data read')), \
                mock.patch.object(Path, 'open', side_effect=AssertionError('Unexpected file open')):
            with self.assertRaisesRegex(RuntimeError, 'outside the public repository'):
                callers.main()
            digest.assert_not_called()
        self.assertFalse(self.out.exists())

    def test_inspection_rejects_each_repository_path_with_ancestor_root(self):
        for option in ('candidate', 'rom', 'out'):
            with self.subTest(option=option):
                target = self.repo / (option + '.dummy')
                self.assert_rejected_before_data_access(self.arguments(**{option: target}))
                self.assertFalse(target.exists())

    def test_inspection_rejects_normalized_repository_output(self):
        target = self.repo / '..' / self.repo.name / 'new-output'
        self.assert_rejected_before_data_access(self.arguments(out=target))
        self.assertFalse(target.exists())

    def test_offline_review_rejects_repository_report_with_ancestor_root(self):
        target = self.repo / 'saved-dummy.json'
        target.write_text('[]', encoding='utf-8')
        self.assert_rejected_before_data_access(self.arguments(**{'review-windows': target}))
        self.assertEqual(target.read_text(encoding='utf-8'), '[]')

    def test_offline_review_rejects_repository_paths_even_if_unused(self):
        for option in ('candidate', 'rom', 'out'):
            with self.subTest(option=option):
                self.assert_rejected_before_data_access(self.arguments(**{
                    'review-windows': self.report, option: self.repo / (option + '.dummy')}))

    def test_offline_review_accepts_private_sibling_with_ancestor_root(self):
        with mock.patch.object(sys, 'argv', self.arguments(**{'review-windows': self.report})), \
                mock.patch.object(callers, 'digest') as digest, \
                contextlib.redirect_stdout(io.StringIO()) as output:
            callers.main()
        self.assertIn('"windows": 0', output.getvalue())
        digest.assert_not_called()
        self.assertFalse(self.out.exists())


if __name__ == '__main__':
    unittest.main()
