"""Check the launcher's descriptions against the save files actually kept.
Uses the player tests' invented chips and a fake game process.
"""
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
from test_ffta2_save_commit import authored, formatted
from test_player_first_save import DIRECTORY_SIZE, PAGE_BYTES, first_write


class SaveMessages(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.saves = self.root / 'saves'
        self.saves.mkdir()
        self.current = self.saves / 'current.bin'

    def test_incomplete_then_complete_first_save_never_promises_a_backup(self):
        session = dict(out=self.root, current=self.current, saves=self.saves, start_digest=None)
        for count in (PAGE_BYTES, DIRECTORY_SIZE):
            (self.root / 'save-memory.bin').write_bytes(first_write(0, count))
            with contextlib.redirect_stdout(io.StringIO()) as output:
                self.assertEqual(play.finish(session, 0), 0)
            self.assertNotIn('backup', output.getvalue())
            self.assertEqual(self.current.exists(), count == DIRECTORY_SIZE)
            if count == PAGE_BYTES:
                self.assertIn('No main save was created', output.getvalue())
        self.assertEqual(play.backup_files(self.saves / 'backups'), [])

    def test_backup_note_requires_previous_progress_even_when_a_chip_was_copied(self):
        profiles = [bytes(play.SAVE_BYTES), b'\xff' * play.SAVE_BYTES, bytes(formatted()), bytes(authored())]
        for index, before in enumerate(profiles):
            with self.subTest(profile=index):
                self.current.write_bytes(before)
                session = dict(out=self.root, current=self.current, saves=self.saves,
                               start_digest=play.digest(self.current))
                (self.root / 'save-memory.bin').write_bytes(authored(seq1=12))
                with contextlib.redirect_stdout(io.StringIO()) as output:
                    self.assertEqual(play.finish(session, 0), 0)
                self.assertEqual('backups/' in output.getvalue(), before == authored())
                self.assertIn(before, [path.read_bytes() for path in play.backup_files(self.saves / 'backups')])

    def test_newer_window_in_review_does_not_make_older_recovery_the_last_session(self):
        package = self.root / 'DevBoot/startup-01'
        native = package / 'native-build-01'
        native.mkdir(parents=True)
        (native / ('ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')).touch(mode=0o700)
        for name, start, result in [('run-20261221-130000', 14, 15), ('run-20261221-120000', 11, 12)]:
            self.current.write_bytes(authored(seq1=start))
            run = package / name
            run.mkdir()
            (run / 'save-memory.bin').write_bytes(authored(seq1=result))
            play.write_marker(package, run, self.current, play.digest(self.current))
        arguments = ['--build', str(self.root), '--saves', str(self.saves)]
        with patch.object(play, 'data_home', return_value=self.root), contextlib.redirect_stdout(io.StringIO()) as log:
            with patch.object(play.subprocess, 'run', return_value=subprocess.CompletedProcess([], 0)) as runner:
                self.assertEqual(play.main(arguments), 0)
        self.assertEqual(self.current.read_bytes(), authored(seq1=12))
        self.assertNotIn('Your last session', log.getvalue())
        self.assertEqual(runner.call_args.kwargs['env']['IVALICE_DEV_START_NOTICE'], play.MIXED_NOTICE)


if __name__ == '__main__':
    unittest.main()
