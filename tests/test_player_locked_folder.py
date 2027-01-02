"""A game folder that this account may not use, as after a Setup run by another user. No game is started.

The folders are really locked: with icacls on Windows, with chmod on Linux."""
import contextlib
import io
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play
from test_ffta2_save_commit import authored

ONLY_THE_SYSTEM = '*S-1-5-18:(OI)(CI)F'
NOBODY_ADDS_FILES = '*S-1-1-0:(WD,AD)'


def change_rights(folder, *options):
    subprocess.run(['icacls', str(folder), *options], capture_output=True, check=True)


@contextlib.contextmanager
def unreadable(path):
    """A file that only another account may open, as long as this lasts."""
    if os.name == 'nt':
        change_rights(path, '/inheritance:r', '/grant', '*S-1-5-18:F')
    else:
        path.chmod(0)
    try:
        yield
    finally:
        if os.name == 'nt':
            change_rights(path, '/reset')
        else:
            path.chmod(0o644)


def may_ignore_rights():
    """An administrator's process may be allowed everything. Then nothing can be locked for this test."""
    if os.name != 'nt':
        return os.geteuid() == 0
    import ctypes
    return bool(ctypes.windll.shell32.IsUserAnAdmin())


@unittest.skipIf(may_ignore_rights(), 'an administrator is not kept out')
class LockedFolder(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.saves = self.base / 'saves'
        self.saves.mkdir()
        (self.saves / 'current.bin').write_bytes(authored())
        self.package = self.base / 'build/DevBoot/startup-20260101-001'
        self.native = self.package / 'native-build-01'
        self.native.mkdir(parents=True)
        (self.native / ('ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')).touch(mode=0o700)

    def lock_program(self):
        """Like v0.4.9 after a Setup run as administrator."""
        if os.name == 'nt':
            self.addCleanup(change_rights, self.native, '/reset', '/T')
            change_rights(self.native, '/inheritance:r', '/grant', ONLY_THE_SYSTEM)
        else:
            self.addCleanup(self.native.chmod, 0o755)
            self.native.chmod(0)

    def lock_package(self):
        """Like a Setup run as administrator in a folder where players may only read."""
        if os.name == 'nt':
            self.addCleanup(change_rights, self.package, '/reset')
            change_rights(self.package, '/deny', NOBODY_ADDS_FILES)
        else:
            self.addCleanup(self.package.chmod, 0o755)
            self.package.chmod(0o555)

    def start(self, *more, code=0):
        """play.py's exit code and error text. The game itself is a stand-in that ends with `code`."""
        errors = io.StringIO()
        game = subprocess.CompletedProcess([], code)
        with patch.object(play, 'data_home', return_value=self.base), \
             patch.object(play.subprocess, 'run', return_value=game) as self.game, \
             contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(errors):
            result = play.main(['--build', str(self.base / 'build'), '--saves', str(self.saves), *more])
        return result, errors.getvalue()

    def check_refusal(self):
        code, text = self.start()
        self.assertEqual(code, play.LOCKED_EXIT)
        self.assertIn('not allowed to use the game folder', text)
        self.assertNotIn('save folder', text)
        self.assertIn('Keep the old folder', text)  # the progress of an earlier session can still be in there
        self.game.assert_not_called()
        self.assertEqual([path.name for path in self.saves.iterdir()], ['current.bin'])
        self.assertEqual((self.saves / 'current.bin').read_bytes(), authored())

    def test_a_locked_game_program_is_named_as_the_reason(self):
        self.lock_program()
        self.check_refusal()

    def test_a_package_folder_without_write_access_is_not_called_a_save_problem(self):
        self.lock_package()
        self.check_refusal()

    def test_an_unreadable_file_of_an_earlier_session_is_named_and_never_skipped(self):
        current = self.saves / 'current.bin'
        progress = bytes(authored(seq1=12))
        run = self.package / 'run-20260101-120000'
        run.mkdir()
        (run / 'save-memory.bin').write_bytes(progress)
        marker = play.write_marker(self.package, run, current, play.digest(current))
        lock = marker.with_suffix('.lock')
        lock.touch()
        for path in (lock, marker, run / 'save-memory.bin'):
            with self.subTest(file=path.name), unreadable(path):
                code, text = self.start()
                self.assertEqual(code, play.UNREAD_EXIT)
                self.assertIn(str(path.parent.resolve() / path.name), text)
                self.assertNotIn('save folder', text)
                self.game.assert_not_called()
                self.assertTrue(marker.is_file())
                self.assertEqual(current.read_bytes(), authored())
        self.assertEqual(self.start()[0], 0)
        self.assertEqual(current.read_bytes(), progress)

    def test_an_unreadable_save_is_still_a_problem_of_the_save_folder(self):
        with unreadable(self.saves / 'current.bin'):
            code, text = self.start()
        self.assertEqual(code, play.BLOCKED_EXIT)
        self.assertIn('save folder', text)

    def test_an_open_folder_starts_and_keeps_no_trace_of_the_question(self):
        self.assertEqual(self.start()[0], 0)
        self.game.assert_called_once()
        self.assertEqual([path.name for path in self.package.iterdir()], ['native-build-01'])

    def test_a_check_writes_nothing(self):
        with patch.object(play, 'require_access', side_effect=AssertionError('only for a real start')):
            self.assertEqual(self.start('--check')[0], 0)

    def test_a_full_disk_is_left_to_the_advice_of_the_save_steps(self):
        with patch.object(Path, 'touch', side_effect=OSError(28, 'No space left on device')):
            play.require_access(play.find_exe(self.base / 'build'))

    def test_the_game_cannot_claim_these_exit_codes(self):
        for code in (play.LOCKED_EXIT, play.UNREAD_EXIT):
            self.assertEqual(self.start(code=code)[0], 1)


if __name__ == '__main__':
    unittest.main()
