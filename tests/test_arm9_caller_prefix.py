"""Dummy-only tests of the single-prefix inspection boundary and static clues."""
import io
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
import inspect_arm9_caller_prefix as prefix
from inspect_arm9_callers import classify


def rows(words, start=0x02001000):
    return [classify(w, start+i*4) for i,w in enumerate(words)]


class PrefixTests(unittest.TestCase):
    def test_one_exact_prefix_read(self):
        stream = mock.Mock()
        stream.read.return_value = b'\0' * 1024
        start, blob = prefix.read_prefix(stream, prefix.BASE+2048)
        self.assertEqual(start, prefix.BASE+1024)
        stream.seek.assert_called_once_with(0x4400)
        stream.read.assert_called_once_with(1024)
        self.assertEqual(len(blob), 1024)

    def test_invalid_bounds_and_truncation(self):
        for address in (prefix.BASE+512, prefix.BASE+2049, prefix.END):
            stream = mock.Mock()
            with self.assertRaises(RuntimeError):
                prefix.read_prefix(stream, address)
            stream.read.assert_not_called()
        with self.assertRaisesRegex(RuntimeError, 'Truncated'):
            prefix.read_prefix(io.BytesIO(b''), prefix.BASE+2048)

    def test_stack_pattern_and_closed_walk_do_not_prove_entry(self):
        data = rows([0xE92D4010, 0xEB000100, 0xE8BD8010])
        result = prefix.analyze(data, data[1]['address'])
        self.assertFalse(result['entry_justified'])
        self.assertTrue(result['hypotheses'][0]['reaches_recorded_site'])
        self.assertEqual(len(result['hypotheses'][0]['calls']), 1)
        self.assertEqual(result['hypotheses'][0]['exits'][0]['kind'], 'return_like')
        summary = prefix.sanitized_summary(result)
        self.assertFalse(summary['entry_justified'])
        self.assertIn('return_like', summary['all_hypothesis_exit_categories'])
        self.assertNotIn('words', summary)

    def test_calls_are_not_followed_and_unknown_branch_exits(self):
        data = rows([0xEB000100, 0xEA000100])
        result = prefix.walk_local(data, data[0]['address'], data[0]['address'])
        self.assertEqual(len(result['visited']), 2)
        self.assertEqual(len(result['calls']), 1)
        self.assertEqual(result['exits'][0]['kind'], 'range_boundary')

    def test_conditional_return_explores_fallthrough_and_unknown_stops(self):
        data = rows([0x112FFF1E, 0xE10F0000])
        result = prefix.walk_local(data, data[0]['address'], data[0]['address'])
        self.assertEqual({e['kind'] for e in result['exits']}, {'return_like', 'unclassified'})

    def test_selection_prefers_visible_return_before_new_reads(self):
        first = {'rows': rows([0xEB000000,0xE1A00000]), 'site':0x02001000, 'start':0x02000F80}
        second = {'rows': rows([0xEB000000,0xE12FFF1E]), 'site':0x02001000, 'start':0x02000F80}
        self.assertLess(prefix.selection_score(second), prefix.selection_score(first))

    def test_cli_rejects_repo_paths_under_ancestor_private_root_before_io(self):
        with tempfile.TemporaryDirectory(prefix='ivalice-prefix-paths-') as temp:
            root = Path(temp).resolve()
            repo, private = root/'repo', root/'private'
            repo.mkdir()
            private.mkdir()
            for option in ('windows', 'rom', 'out'):
                with self.subTest(option=option):
                    paths = {'private-root':root, 'public-repo':repo, 'windows':private/'dummy.json',
                             'rom':private/'dummy.bin', 'out':private/'new'}
                    paths[option] = repo/'..'/'repo'/'dummy'
                    argv = ['prefix']+[v for k,p in paths.items() for v in ('--'+k,str(p))]
                    with mock.patch.object(sys, 'argv', argv), mock.patch.object(prefix, 'digest') as digest, \
                            mock.patch.object(Path, 'read_text', side_effect=AssertionError('data read')):
                        with self.assertRaisesRegex(RuntimeError, 'outside the public repository'):
                            prefix.main()
                        digest.assert_not_called()
                    self.assertFalse((private/'new').exists())

    def test_fresh_private_sibling_is_allowed_but_existing_output_rejected(self):
        with tempfile.TemporaryDirectory(prefix='ivalice-prefix-paths-') as temp:
            root = Path(temp).resolve()
            repo = root/'repo'
            repo.mkdir()
            out = root/'private'/'new'
            prefix.validate_paths(root, repo, root/'private'/'dummy.json', root/'private'/'dummy.bin', out)
            out.mkdir(parents=True)
            with self.assertRaises(RuntimeError):
                prefix.validate_paths(root, repo, root/'private'/'dummy.json', root/'private'/'dummy.bin', out)


if __name__ == '__main__':
    unittest.main()
