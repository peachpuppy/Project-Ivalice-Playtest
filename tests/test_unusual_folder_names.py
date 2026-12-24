"""Setup in a folder whose path has letters of another language (C:\\Users\\José, C:\\Users\\Łukasz)."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / 'tools'))
import build_from_rom  # noqa: E402
from python_command import python_command  # noqa: E402


class UnusualFolderNames(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name) / 'José Łukasz'
        self.folder.mkdir()

    def test_a_script_can_print_and_write_its_own_path(self):
        script = self.folder / 'print_path.py'
        script.write_text('from pathlib import Path\nprint(__file__)\n'
                          'Path(__file__).with_suffix(".txt").write_text(__file__)\n', encoding='utf-8')
        result = subprocess.run(python_command(script), capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.decode('utf-8').strip(), str(script))
        self.assertEqual(script.with_suffix('.txt').read_text(encoding='utf-8'), str(script))

    def test_the_translator_never_gets_the_path_of_the_folder(self):
        """It cannot open such a path on Windows, so it works with names inside its own folder."""
        entry = {'bank': 'authored', 'config': 'config', 'bin': 'bin', 'files': {}}
        done = subprocess.CompletedProcess([], 0, b'', b'')
        with mock.patch.object(build_from_rom.subprocess, 'run', return_value=done) as run:
            build_from_rom.translate(Path('translator'), self.folder, entry, {'config': b'', 'bin': b''}, {})
        command, options = run.call_args.args[0], run.call_args.kwargs
        self.assertFalse([word for word in command if self.folder.name in word])
        self.assertEqual(Path(options['cwd']).parent, self.folder)

    def test_the_game_says_that_its_file_names_are_utf_8(self):
        launcher = REPO / 'tools' / 'launcher'
        self.assertIn('>UTF-8</activeCodePage>', (launcher / 'ivalice_game.manifest').read_text(encoding='utf-8'))
        self.assertIn('#if defined(IVALICE_GAME)\n1 24 "ivalice_game.manifest"',
                      (launcher / 'ivalice_launcher.rc').read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
