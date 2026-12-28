"""Check that recovering one session cannot prune another session's only saved copy.
The launcher tests supply synthetic save chips. All files stay in a temporary profile.
"""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from test_ffta2_save_commit import authored


class RecoveryRollover(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.package = Path(temporary.name)
        self.saves = self.package / 'saves'
        self.backups = self.saves / 'backups'
        self.backups.mkdir(parents=True)
        self.current = self.saves / 'current.bin'
        self.original = bytes(authored())
        self.current.write_bytes(self.original)
        self.newest = bytes(authored(seq1=12))

        # Distinct saved directories fill the retention limit before recovery starts.
        first_sequence = 20
        for index in range(play.KEEP_BACKUPS):
            path = self.backups / f'save-20250101-120000-{index:06d}.bin'
            path.write_bytes(authored(seq1=first_sequence + index))
        self.history = [path.read_bytes() for path in play.backup_files(self.backups)]
        self.assertEqual(len(self.history), play.KEEP_BACKUPS)

    def leave_session(self, name, output):
        run = self.package / name
        run.mkdir()
        (run / 'save-source.bin').write_bytes(self.original)
        (run / 'save-memory.bin').write_bytes(output)
        play.write_marker(self.package, run, self.current, play.digest(self.current))

    def recover_both(self, alternate):
        self.leave_session('run-20261221-120000', alternate)
        self.leave_session('run-20261221-130000', self.newest)
        play.recover(self.package, self.saves, self.current)
        self.assertEqual(self.current.read_bytes(), self.newest)
        retained = [path.read_bytes() for path in play.backup_files(self.backups)]
        self.assertCountEqual(retained, self.history[1:] + [self.original])
        self.assertFalse(list(self.package.glob('session-*.json')))
        return [path.read_bytes() for path in (self.saves / 'review').glob('*.bin') if not path.is_symlink()]

    def test_alternate_progress_in_the_evicted_backup_goes_to_review(self):
        oldest = self.history[0]
        self.assertEqual(self.recover_both(oldest), [oldest])

    def test_review_directory_alias_does_not_count_a_rotating_backup(self):
        review = self.saves / 'review'
        try:
            review.symlink_to(self.backups, target_is_directory=True)
        except OSError as error:
            if sys.platform == 'win32' and error.winerror in (5, 1314):
                self.skipTest('Windows did not permit creating a directory link')
            raise
        self.recover_both(self.history[0])
        self.assertEqual([p.read_bytes() for p in review.glob('review-*.bin')], [self.history[0]])

    def test_review_link_to_evicted_backup_cannot_replace_an_independent_copy(self):
        review = self.saves / 'review'
        review.mkdir()
        alias = review / 'review-alias.bin'
        oldest = play.backup_files(self.backups)[0]
        try:
            alias.symlink_to(oldest)
        except OSError as error:
            # Windows may deny symbolic links without Developer Mode or the create-link privilege.
            if sys.platform == 'win32' and error.winerror in (5, 1314):
                self.skipTest('Windows denied symbolic link creation')
            raise
        self.assertEqual(self.recover_both(self.history[0]), [self.history[0]])
        self.assertTrue(alias.is_symlink())
        self.assertFalse(alias.exists())

    def test_alternate_progress_in_a_retained_backup_needs_no_review_copy(self):
        newest_backup = self.history[-1]
        self.assertEqual(self.recover_both(newest_backup), [])

    def test_incomplete_backup_scan_cannot_retire_the_only_alternate(self):
        self.leave_session('run-20261221-120000', self.history[0])
        self.leave_session('run-20261221-130000', self.newest)
        newest_backup = play.backup_files(self.backups)[-1]
        check_copy = play.has_retained_backup
        original_lstat = Path.lstat
        original_is_file = Path.is_file

        def denied(path, *args, **kwargs):
            if path == newest_backup:
                raise PermissionError('Temporary backup metadata failure')
            return original_lstat(path, *args, **kwargs)

        def hidden(path, *args, **kwargs):
            return False if path == newest_backup else original_is_file(path, *args, **kwargs)

        def partial_scan(saves, data):
            # Only the conflict check loses access. A later rotation can see all twenty copies.
            with patch.object(Path, 'is_file', hidden), patch.object(Path, 'is_symlink', return_value=False):
                with patch.object(Path, 'lstat', denied):
                    return check_copy(saves, data)

        with patch.object(play, 'has_retained_backup', partial_scan), self.assertRaises(PermissionError):
            play.recover(self.package, self.saves, self.current)
        self.assertEqual(len(list(self.package.glob('session-*.json'))), 2)
        self.assertEqual(self.current.read_bytes(), self.original)
        play.recover(self.package, self.saves, self.current)
        self.assertEqual(self.current.read_bytes(), self.newest)
        review = [path.read_bytes() for path in (self.saves / 'review').glob('*.bin')]
        self.assertEqual(review, [self.history[0]])
        self.assertFalse(list(self.package.glob('session-*.json')))

    def test_cleanup_scan_failure_after_publication_waits_for_the_next_save(self):
        self.leave_session('run-20261221-130000', self.newest)
        list_copies = play.backup_files

        def fail_after_publication(folder):
            if self.current.read_bytes() == self.newest:
                raise PermissionError('Backup directory is temporarily unavailable')
            return list_copies(folder)

        with patch.object(play, 'backup_files', fail_after_publication):
            self.assertTrue(play.recover(self.package, self.saves, self.current))
        self.assertEqual(self.current.read_bytes(), self.newest)
        self.assertFalse(list(self.package.glob('session-*.json')))
        self.assertEqual(len(list_copies(self.backups)), play.KEEP_BACKUPS + 1)
        play.replace_current(self.saves, self.current, bytes(authored(seq1=13)))
        retained = [path.read_bytes() for path in list_copies(self.backups)]
        self.assertEqual(len(retained), play.KEEP_BACKUPS)
        self.assertIn(self.newest, retained)


if __name__ == '__main__':
    unittest.main()
