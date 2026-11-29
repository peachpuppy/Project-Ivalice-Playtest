"""Check the private builder's IPO selection with a mocked compiler."""

from contextlib import redirect_stderr
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build_private_dev_boot as builder
from dev_boot_build_inputs import prepared_build_inputs


class RuntimeIpoOptions(unittest.TestCase):
    def test_release_opt_in_and_default_reset_the_same_cache(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / 'DevBoot'
            package = root / 'startup-authored'
            package.mkdir(parents=True)
            (package / 'preparation.json').write_text('{}')
            prepared = prepared_build_inputs()
            for filename, data in prepared.items():
                (package / filename).write_bytes(data)
            cmake = root / 'authored-cmake'
            cmake.touch()
            base = ['build_private_dev_boot.py', '--package', str(package), '--source', str(root),
                    '--private-root', str(root), '--cmake', str(cmake), '--configuration', 'Release']

            def compile_authored(command, **kwargs):
                if '--build' in command:
                    build = Path(command[command.index('--build') + 1])
                    relative = 'Release/ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot'
                    executable = build / relative
                    executable.parent.mkdir(parents=True, exist_ok=True)
                    executable.write_bytes(b'AUTHORED MOCK, NEVER RUN')
                return subprocess.CompletedProcess(command, 0)

            for number, enabled in enumerate((True, False), 1):
                label = 'native-build-{:02d}'.format(number)
                argv = base + ['--label', label] + (['--runtime-ipo'] if enabled else [])
                with patch.object(sys, 'argv', argv), patch.object(builder, 'mixer_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'video_identity', return_value={'compiled_sha256':'authored-mock'}), patch.object(builder, 'soft3d_identity', return_value={'compiled_sha256':'authored-mock'}), \
                     patch.object(builder.subprocess, 'run', side_effect=compile_authored):
                    self.assertEqual(builder.main(), 0)
                record = json.loads((package / label / 'build.json').read_bytes())
                wanted = '-DIVALICE_DEV_RUNTIME_IPO=' + ('ON' if enabled else 'OFF')
                self.assertEqual([arg for arg in record['configure'] if arg.startswith('-DIVALICE_DEV_RUNTIME_IPO=')], [wanted])
                self.assertIs(record['runtime_ipo'], enabled)
                self.assertIn('--parallel', record['build'])
            self.assertEqual((package / 'profile.cmake').read_bytes(), prepared['profile.cmake'])

    def test_debug_opt_in_rejected_before_private_activity(self):
        argv = ['build_private_dev_boot.py', '--package', 'unused', '--source', 'unused', '--runtime-ipo']
        with patch.object(sys, 'argv', argv), patch.object(builder, 'activity') as activity:
            with redirect_stderr(io.StringIO()) as stderr, self.assertRaises(SystemExit) as error:
                builder.main()
        self.assertEqual(error.exception.code, 2)
        self.assertIn('--runtime-ipo requires --configuration Release', stderr.getvalue())
        activity.assert_not_called()


if __name__ == '__main__':
    unittest.main()
