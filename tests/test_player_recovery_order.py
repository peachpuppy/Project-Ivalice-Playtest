"""Exercise interrupted launcher recovery using the save test suite's invented chips.
Run through unittest discovery with the other player tests.
"""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from test_ffta2_save_commit import authored


class RecoveryOrder(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.package = Path(temporary.name)
        self.saves = self.package / 'saves'
        self.saves.mkdir()
        self.current = self.saves / 'current.bin'
        self.original = bytes(authored())
        self.newest = bytes(authored(seq1=12))
        self.other = bytes(authored(seq1=13))
        # The player restored an earlier backup, then saved again. The resulting bytes
        # match the starting point of an older window that also died without closing.
        self.leave_session('run-20261221-120000', self.newest, self.other)
        self.leave_session('run-20261221-130000', self.original, self.newest)

    def leave_session(self, name, start, output):
        self.current.write_bytes(start)
        run = self.package / name
        run.mkdir()
        (run / 'save-source.bin').write_bytes(start)
        (run / 'save-memory.bin').write_bytes(output)
        play.write_marker(self.package, run, self.current, play.digest(self.current))

    def test_preview_offers_only_one_recovery_and_leaves_both_records(self):
        preview = play.recover(self.package, self.saves, self.current, apply=False)
        self.assertIn('review folder', preview)
        self.assertEqual(self.current.read_bytes(), self.original)
        self.assertEqual(len(list(self.package.glob('session-*.json'))), 2)
        self.assertFalse((self.saves / 'review').exists())

    def test_older_window_cannot_replace_newly_recovered_progress(self):
        message = play.recover(self.package, self.saves, self.current)
        self.assertNotIn('was not replaced', message)
        self.assertIn('backups/', message)
        self.assertEqual(self.current.read_bytes(), self.newest)
        review = self.saves / 'review'
        self.assertEqual([path.read_bytes() for path in review.glob('*.bin')], [self.other])
        backups = play.backup_files(self.saves / 'backups')
        self.assertEqual([path.read_bytes() for path in backups], [self.original])
        self.assertIsNone(play.recover(self.package, self.saves, self.current))


if __name__ == '__main__':
    unittest.main()
