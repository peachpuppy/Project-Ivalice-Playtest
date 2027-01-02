"""Authored files and a mocked session: the Linux launcher's log file and its message. No game, no window."""
import io
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / 'tools'))
if os.name != 'nt':
    import linux_launcher as launcher
    import play

sys.path.insert(0, str(REPO / 'tests'))
from test_linux_setup_window import *  # the windows of Setup are tested together with the launcher

FAKE_MESSAGE = '#!/bin/sh\ncat > "$(dirname "$0")/shown.txt"\n'


@unittest.skipIf(os.name == 'nt', 'Linux launcher')
class LinuxLauncher(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name) / 'game folder é'
        self.native = self.root / 'build/DevBoot/startup-1/native-build-01'
        self.native.mkdir(parents=True)
        (self.native / 'ivalice_dev_boot').write_bytes(b'AUTHORED MOCK, NEVER RUN')
        (self.native / 'ivalice_dev_boot').chmod(0o700)
        program = self.native / 'ivalice_message'
        program.write_text(FAKE_MESSAGE)
        program.chmod(0o755)
        (self.root / 'VERSION.txt').write_text('Project Ivalice test 1\nsecond line\n')
        self.data = Path(self.tmp.name) / 'data'
        change = patch.dict(os.environ, {'XDG_DATA_HOME': str(self.data)})
        change.start()
        self.addCleanup(change.stop)

    def shown(self):
        path = self.native / 'shown.txt'
        return path.read_text(encoding='utf-8') if path.exists() else None

    def run_launcher(self, session, *more):
        """The launcher in a process of its own without a terminal; `session` is the body of play.main."""
        code = ('import sys; sys.path.insert(0, %r)\nimport linux_launcher as l, play\n'
                'def fake(arguments):\n    import os, subprocess, sys\n    %s\n'
                'play.main = fake\nsys.exit(l.main(%r))\n'
                % (str(REPO / 'tools'), session, ['--root', str(self.root), '--version', 'standard'] + list(more)))
        return subprocess.run([sys.executable, '-B', '-c', code], stdin=subprocess.DEVNULL, capture_output=True, text=True)

    def log(self, name='last-session.txt'):
        return (self.root / name).read_text(encoding='utf-8')

    def test_a_good_session_keeps_its_text_and_shows_nothing(self):
        done = self.run_launcher("print('from play'); sys.stdout.flush(); "
                                 "subprocess.run(['sh', '-c', 'echo from the game; echo and its errors >&2']); return 0")
        self.assertEqual((done.returncode, done.stdout, done.stderr), (0, '', ''))
        self.assertEqual(self.log().splitlines(),
                         ['Project Ivalice: text of the last session', 'from play', 'from the game', 'and its errors'])
        self.assertIsNone(self.shown())
        self.run_launcher("print('second'); return 0")
        self.assertNotIn('from play', self.log())  # the last session only

    def test_arguments_reach_play(self):
        done = self.run_launcher("print(arguments); return 0", '--saves', '/x y', '--controls', '/c')
        self.assertEqual(done.returncode, 0)
        self.assertIn(repr(['--build', str(self.root.resolve() / 'build'), '--version', 'standard', '--controls', '/c',
                            '--saves', '/x y']), self.log())

    def test_a_refused_save_folder_is_shown_with_its_reason(self):
        saves = self.data / 'project-ivalice/saves'
        done = self.run_launcher("return play.blocked(%r, OSError(28, 'No space left on device'))" % str(saves))
        self.assertEqual(done.returncode, play.BLOCKED_EXIT)
        text = self.shown()
        self.assertTrue(text.startswith('Project Ivalice test 1\nProject Ivalice could not write to your save folder:\n%s\n' % saves))
        self.assertIn('Reason: [Errno 28] No space left on device', text)
        self.assertIn('Details are in:\n%s' % (self.root.resolve() / 'last-session.txt'), text)
        self.assertIn('No space left on device', self.log())
        self.assertNotIn('Your main save was not changed', self.log())

    def test_an_unreadable_file_of_an_earlier_session_is_shown_with_its_path(self):
        self.run_launcher("return play.unread(PermissionError(13, 'Permission denied', '/game (1)/session-1.lock'))")
        self.assertIn('\nReason: /game (1)/session-1.lock: Permission denied\n', self.shown())

    def test_startup_failure_after_recovery_does_not_claim_an_unchanged_save(self):
        from test_ffta2_save_commit import authored
        saves = self.data / 'project-ivalice/saves'
        saves.mkdir(parents=True)
        current = saves / 'current.bin'
        current.write_bytes(authored())
        package = self.native.parent
        run = package / 'run-20261221-120000'
        run.mkdir()
        recovered = authored(seq1=12)
        (run / 'save-memory.bin').write_bytes(recovered)
        marker = play.write_marker(package, run, current, play.digest(current))
        marker.with_suffix('.lock').touch()  # The test process is alive, but the old game is gone.

        # A missing controls file stops startup after recovery and before any game is launched.
        command = [sys.executable, '-B', str(REPO / 'tools/linux_launcher.py'), '--root', str(self.root),
                   '--controls', str(self.root / 'missing.ini')]
        done = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True)
        self.assertEqual(done.returncode, 1)
        self.assertEqual(current.read_bytes(), recovered)
        self.assertIn('controls file not found', self.shown())
        self.assertNotIn('Your save was not changed', self.shown())

    def test_every_exit_code_has_the_windows_text(self):
        source = (REPO / 'tools/launcher/ivalice_launcher.c').read_text(encoding='utf-8')
        windows = ''.join(re.findall(r'L"((?:[^"\\]|\\.)*)"', source)).replace('\\n', '\n').replace('\\"', '"')
        squeeze = lambda text: re.sub(r'\s+', ' ', text)
        for code, sentences in {
            play.REVIEW_EXIT: ['The progress you saved in this session was kept, but not as your main save.',
                               'The newer main save was not replaced.',
                               'close the game, rename current.bin in the "saves" folder, copy the review file there'],
            play.BLOCKED_EXIT: ['could not write to your save folder', 'Keep the game folder.',
                                'First check that neither the disk of that folder nor the disk of the game folder is full, '
                                'and that you are allowed to change files in that folder.'],
            play.KEPT_EXIT: ['The game ended with an error, but the progress you saved was kept.'],
            play.DAMAGED_EXIT: ['Your save file is damaged or is not a game save, so the game was not started. The file was not changed.',
                                'If available, check the log for a suggested .bin file.',
                                'rename the damaged current.bin in the "saves" folder',
                                'If no backup exists, keep the damaged file'],
            play.LOCKED_EXIT: ['This account is not allowed to use the game folder, so the game was not started. '
                               'Your saves were not changed.',
                               'Keep the old folder: it may hold progress from a session that did not close normally.'],
            play.UNREAD_EXIT: ['could not open a file that an earlier session left in the game folder, so the game was '
                               'not started. The file may hold progress that is not in your main save yet.',
                               'Keep this folder and start the game again.'],
            play.TRADE_EXIT: ['Trade does not work in this version yet, so the game had to stop.',
                              'The progress you saved is kept. Start the game again to play on.'],
            1: ['The game session ended with an error (code', 'Check your progress before restoring a backup.'],
        }.items():
            text = launcher.message(code, Path('/s/saves'), Path('/g/last-session.txt'))
            for sentence in sentences:
                self.assertIn(sentence, squeeze(windows))
                self.assertIn(sentence, squeeze(text))
            if code != play.TRADE_EXIT:  # a known gap, nothing to look up
                self.assertIn('/g/last-session.txt', text)
        self.assertNotIn('Copies of earlier saves are in', windows)
        self.assertNotIn('Copies of earlier saves are in', launcher.message(play.DAMAGED_EXIT, Path('/s'), None))
        self.assertIsNone(launcher.message(0, Path('/s'), None))
        self.assertIn('No log could be written.', launcher.message(4, Path('/s'), None))

    def test_a_crash_of_the_launcher_itself_is_not_silent(self):
        done = self.run_launcher("raise RuntimeError('authored')")
        self.assertEqual(done.returncode, 1)
        self.assertIn('RuntimeError: authored', self.log())
        self.assertIn('Reason: RuntimeError: authored', self.shown())
        done = self.run_launcher("sys.exit(2)")
        self.assertEqual(done.returncode, 2)

    def test_ctrl_c_ends_without_a_traceback(self):
        done = self.run_launcher("raise KeyboardInterrupt")
        self.assertEqual((done.returncode, done.stderr), (130, ''))
        self.assertIn('Closed with Ctrl+C. If you saved in the game, that save is picked up at the next start.', self.log())
        self.assertNotIn('Traceback', self.log())
        self.assertIsNone(self.shown())

    def test_a_folder_without_a_built_game_says_run_setup(self):
        with patch.object(launcher, 'show', return_value=True) as show, patch.object(play, 'main', return_value=1), \
             patch.object(sys, 'stdout', io.StringIO()), patch.object(sys, 'stderr', io.StringIO()):
            (self.native / 'ivalice_dev_boot').unlink()
            with patch.object(launcher, 'open_log', return_value=(None, None)):
                self.assertEqual(launcher.main(['--root', str(self.root)]), 1)
        self.assertIn('"Project Ivalice Setup" in this folder first', show.call_args[0][2])

    @unittest.skipIf(os.name != 'nt' and os.geteuid() == 0, 'root is not kept out')
    def test_a_locked_game_folder_is_not_called_unbuilt(self):
        self.addCleanup(self.native.chmod, 0o755)
        self.native.chmod(0)
        code = ('import sys; sys.path.insert(0, %r)\nimport linux_launcher as l\n'
                'l.show = lambda build, title, text: print(text) or True\nsys.exit(l.main(["--root", %r]))\n'
                % (str(REPO / 'tools'), str(self.root)))
        done = subprocess.run([sys.executable, '-B', '-c', code], stdin=subprocess.DEVNULL, capture_output=True, text=True)
        self.assertEqual(done.returncode, play.LOCKED_EXIT)
        self.assertIn('not allowed to use the game folder', done.stdout)
        self.assertNotIn('has not been built', done.stdout)

    def test_sudo_is_refused_before_anything_is_written(self):
        with patch.object(os, 'geteuid', return_value=0), patch.dict(os.environ, {'SUDO_UID': '1000'}), \
             patch.object(play, 'main', side_effect=AssertionError('nothing may start')), \
             patch.object(sys, 'stderr', io.StringIO()) as said:
            self.assertEqual(launcher.main(['--root', str(self.root)]), 1)
        self.assertIn('without sudo', said.getvalue())
        self.assertFalse((self.root / 'last-session.txt').exists())
        self.assertFalse(self.data.exists())

    def test_a_second_copy_uses_the_next_log(self):
        first = launcher.open_log([self.root])
        second = launcher.open_log([self.root])
        self.assertEqual([first[1].name, second[1].name], ['last-session.txt', 'last-session-2.txt'])
        os.write(first[0], b'kept\n')
        # A game that outlives its launcher still holds the log.
        still = os.dup(first[0])
        os.close(first[0])
        os.close(second[0])
        third = launcher.open_log([self.root])
        self.assertEqual(third[1].name, 'last-session-2.txt')
        self.assertIn('kept', self.log())
        os.close(still)
        os.close(third[0])
        again = launcher.open_log([self.root])
        self.assertEqual(again[1].name, 'last-session.txt')
        self.assertNotIn('kept', self.log())
        os.close(again[0])

    def test_a_folder_that_cannot_be_written(self):
        blocked = self.root / 'a file'
        blocked.write_text('not a folder')
        number, path = launcher.open_log([blocked, self.data / 'project-ivalice'])
        self.assertEqual(path, self.data / 'project-ivalice/last-session.txt')
        os.close(number)
        self.assertEqual(launcher.open_log([blocked]), (None, None))
        # A full disk accepts the name but not the text.
        with patch.object(launcher.os, 'write', side_effect=OSError(28, 'full')):
            self.assertEqual(launcher.open_log([self.root]), (None, None))
        # A link is not followed.
        target = self.root / 'other.txt'
        target.write_text('mine')
        (self.root / 'last-session.txt').unlink()
        (self.root / 'last-session.txt').symlink_to(target)
        self.assertEqual(launcher.open_log([self.root]), (None, None))
        self.assertEqual(target.read_text(), 'mine')

    def test_hard_link_keeps_the_other_file_intact(self):
        original = self.root / 'notes.txt'
        original.write_text('keep this')
        os.link(original, self.root / 'last-session.txt')
        self.check_fallback_log()
        self.assertEqual(original.read_text(), 'keep this')

    def test_large_log_is_left_alone(self):
        path = self.root / 'last-session.txt'
        limit = 128 * 1024 * 1024
        with path.open('wb') as stream:
            stream.seek(limit - 1)
            stream.write(b'!')
        self.check_fallback_log()
        self.assertEqual(path.stat().st_size, limit)
        with path.open('rb') as stream:
            stream.seek(-1, os.SEEK_END)
            self.assertEqual(stream.read(), b'!')

    def test_log_just_below_limit_can_be_reused(self):
        path = self.root / 'last-session.txt'
        with path.open('wb') as stream:
            stream.truncate(128 * 1024 * 1024 - 1)
        number, selected = launcher.open_log([self.root])
        self.assertIsNotNone(number)
        self.addCleanup(os.close, number)
        self.assertEqual(selected, path)
        self.assertLess(path.stat().st_size, 128)

    def test_pipe_is_left_alone(self):
        path = self.root / 'last-session.txt'
        os.mkfifo(path)
        self.check_fallback_log()
        self.assertTrue(path.is_fifo())

    def check_fallback_log(self):
        fallback = self.data / 'project-ivalice'
        number, path = launcher.open_log([self.root, fallback])
        self.assertIsNotNone(number)
        self.addCleanup(os.close, number)
        self.assertEqual(path, fallback / 'last-session.txt')
        self.assertTrue(path.read_bytes().startswith(b'Project Ivalice:'))

    def test_no_terminal_needed_and_a_terminal_gets_everything(self):
        import pty
        parent, child = pty.openpty()
        code = ('import sys; sys.path.insert(0, %r)\nimport linux_launcher as l, play\n'
                'def fake(a):\n    import subprocess\n    print("from play", flush=True)\n'
                '    subprocess.run(["echo", "from the game"])\n    return 5\n'
                'play.main = fake\nsys.exit(l.main(%r))\n' % (str(REPO / 'tools'), ['--root', str(self.root)]))
        run = subprocess.Popen([sys.executable, '-B', '-c', code], stdin=child, stdout=child, stderr=child)
        os.close(child)
        seen = b''
        while True:
            try:
                part = os.read(parent, 4096)
            except OSError:
                break
            if not part:
                break
            seen += part
        os.close(parent)
        self.assertEqual(run.wait(), 5)
        for words in ('from play', 'from the game', 'the progress you saved was kept'):
            self.assertIn(words, seen.decode())
        self.assertIn('from the game', self.log())
        self.assertIsNone(self.shown())  # printed, not shown


@unittest.skipIf(os.name == 'nt', 'Linux launcher')
class PlayScripts(unittest.TestCase):
    def test_scripts_name_their_version(self):
        for version in ('standard', 'widescreen'):
            script = REPO / 'tools/launcher/linux' / ('play-%s.sh' % version)
            self.assertEqual(subprocess.run(['bash', '-n', str(script)]).returncode, 0)
            self.assertIn('linux_launcher.py" --root "$ROOT" --version %s "$@"' % version, script.read_text())


if __name__ == '__main__':
    unittest.main()
