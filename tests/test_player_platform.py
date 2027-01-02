from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
import os
import sys
from pathlib import Path, PurePosixPath
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import play


class PlatformResolution(unittest.TestCase):
    def test_data_dir(self):
        for base, user_home, expected in [
            (None, "/home/deck", "/home/deck/.local/share/project-ivalice"),
            ("", "/home/deck", "/home/deck/.local/share/project-ivalice"),
            ("rel", "/home/deck", "/home/deck/.local/share/project-ivalice"),
            ("/run/media/SD Card/data", "/home/deck", "/run/media/SD Card/data/project-ivalice"),
            ("/home/deck/data/", "/home/deck", "/home/deck/data/project-ivalice"),
        ]:
            with self.subTest(base=base):
                self.assertEqual(play.xdg_data_home(base, PurePosixPath(user_home)), PurePosixPath(expected))

    def test_select_native_game(self):
        for windows, files, expected in [
            (False, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-02/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-01/ivalice_dev_boot"),
            (True, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-02/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-02/ivalice_dev_boot.exe"),
            (True, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-01/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-01/ivalice_dev_boot.exe"),
            (False, ["startup-20261128-966/native-build-01/ivalice_dev_boot", "startup-20261128-966/native-build-01/ivalice_dev_boot.exe"], "startup-20261128-966/native-build-01/ivalice_dev_boot"),
            (True, ["startup-20261128-966/native-build-01/ivalice_dev_boot"], None),
            (False, ["startup-20261128-966/native-build-01/ivalice_dev_boot.exe"], None),
            (False, ["startup-20261128-966/native-build-11/ivalice_dev_boot", "startup-20261128-966/native-build-02/ivalice_dev_boot"], "startup-20261128-966/native-build-11/ivalice_dev_boot"),
            (True, [], None),
        ]:
            with self.subTest(files=files), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                for item in files:
                    target = root / 'DevBoot' / item
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.touch()
                if expected is None:
                    with self.assertRaises(ValueError) as refused:
                        play.find_exe(root, windows=windows)
                    self.assertEqual(str(refused.exception), 'The game has not been built yet. Run %s first.' %
                                     ('Setup.cmd' if windows else './setup.sh'))
                else:
                    self.assertEqual(play.find_exe(root, windows=windows), root / 'DevBoot' / expected)

    def test_windows_setup_stopped_before_the_player_was_ready(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for index, evidence in enumerate(('tools/llvm-mingw/bin/partial', 'setup-output.txt',
                                               'setup-log.txt', 'setup-in-progress.lock',
                                               'build/DevBoot/startup-demo/run-old/pending')):
                with self.subTest(evidence=evidence):
                    folder = root / str(index)
                    build = folder / 'build'
                    old = folder / evidence
                    old.parent.mkdir(parents=True)
                    old.write_bytes(b'keep')
                    with self.assertRaisesRegex(play.IncompleteSetup, 'new writable folder and run Setup.cmd there'):
                        play.find_exe(build, windows=True)
                    self.assertEqual(old.read_bytes(), b'keep')
                    player = build / 'DevBoot/startup-demo/native-build-01/ivalice_dev_boot.exe'
                    player.parent.mkdir(parents=True)
                    player.touch()
                    self.assertEqual(play.find_exe(build, windows=True), player)
            # Cancelling the initial file picker leaves no installation output.
            with self.assertRaisesRegex(ValueError, 'Run Setup.cmd first'):
                play.find_exe(root / 'build', windows=True)

    def test_only_an_incomplete_setup_requests_a_fresh_extraction(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            args = ['--build', str(root / 'build'), '--controls', str(root / 'custom.ini'), '--check']
            for failure, expected in ((play.IncompleteSetup('missing player'), play.SETUP_EXIT),
                                      (ValueError('invalid option'), 1)):
                with patch.object(play, 'find_exe', side_effect=failure), redirect_stderr(StringIO()) as error:
                    self.assertEqual(play.main(args), expected)
                    self.assertIn('Cannot start: ' + str(failure), error.getvalue())

            session = {'out': root / 'run', 'current': root / 'current.bin', 'start_digest': None}
            with patch.object(play, 'os', wraps=os) as platform, redirect_stdout(StringIO()):
                platform.name = 'nt'
                self.assertEqual(play.finish(session, play.SETUP_EXIT), 1)
                platform.name = 'posix'
                self.assertEqual(play.finish(session, play.SETUP_EXIT), play.SETUP_EXIT)


if __name__ == '__main__':
    unittest.main()
