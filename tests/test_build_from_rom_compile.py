"""How tools/build_from_rom.py and tools/build_private_dev_boot.py compile the ARM9 body on Linux:
as the recipe's equal parts with several compilers at once, plus the "still compiling" line.
Mocked compiler and authored text only: no ROM, no generated game code, nothing is compiled."""
import io
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import build_from_rom as B  # noqa: E402
import build_private_dev_boot as builder  # noqa: E402
import split_cpu0_body as S  # noqa: E402
from dev_boot_build_inputs import prepared_build_inputs  # noqa: E402


class CompileCommand(unittest.TestCase):
    def command(self, linux, jobs, parts, banks=()):
        seen = []
        with patch.object(B, 'run_with_heartbeat', side_effect=lambda command, *a, **k: seen.append(command) or 0), \
             patch.object(B, 'say'):
            B.compile_package(Path('devboot'), Path('final'), Path('ndsrecomp'), jobs, parts, linux=linux,
                              split_banks=banks)
        return seen[0]

    def test_linux_passes_each_split_copy_bank(self):
        command = self.command(True, 16, 16, ['copy_cpu0_244=9', 'copy_cpu0_240=7'])
        at = [i for i, x in enumerate(command) if x == '--split-bank']
        self.assertEqual([command[i + 1] for i in at], ['copy_cpu0_244=9', 'copy_cpu0_240=7'])

    def test_linux_compiles_the_parts_with_the_requested_jobs(self):
        command = self.command(True, 16, 16)
        self.assertIn('--sdl-window', command)
        self.assertEqual(command[command.index('--jobs') + 1], '16')
        self.assertEqual(command[command.index('--cpu0-parts') + 1], '16')
        self.assertIn('--generated-opt=-O1', command)

    def test_linux_without_a_split_recipe_keeps_the_one_file(self):
        command = self.command(True, 4, 0)
        self.assertNotIn('--cpu0-parts', command)
        self.assertEqual(command[command.index('--jobs') + 1], '4')

    def test_windows_developer_route_is_unchanged(self):
        command = self.command(False, 16, 16, ['copy_cpu0_244=9'])
        self.assertFalse([x for x in command if x.startswith('--generated-opt')])
        for flag in ('--sdl-window', '--jobs', '--cpu0-parts', '--split-bank'):
            self.assertNotIn(flag, command)


class SetupCache(unittest.TestCase):
    def test_sync_keeps_unchanged_files_untouched(self):
        with tempfile.TemporaryDirectory() as temporary:
            src, dst = Path(temporary) / 'src', Path(temporary) / 'dst'
            (src / 'runtime').mkdir(parents=True)
            (src / 'runtime' / 'a.c').write_bytes(b'int a;\n')
            (src / 'runtime' / 'b.c').write_bytes(b'int b;\n')
            (src / '.git').mkdir()
            (src / '.git' / 'HEAD').write_text('x')
            B.sync_tree(src, dst)
            old = 1_000_000_000
            for name in ('a.c', 'b.c'):
                os.utime(dst / 'runtime' / name, (old, old))
            (src / 'runtime' / 'b.c').write_bytes(b'int b = 2;\n')
            (src / 'runtime' / 'c.c').write_bytes(b'int c;\n')
            (dst / 'runtime' / 'stale.c').write_bytes(b'gone')
            B.sync_tree(src, dst)
            self.assertEqual((dst / 'runtime' / 'a.c').stat().st_mtime, old)  # same bytes: not rebuilt
            self.assertGreater((dst / 'runtime' / 'b.c').stat().st_mtime, old)  # changed: rebuilt
            self.assertEqual((dst / 'runtime' / 'b.c').read_bytes(), b'int b = 2;\n')
            self.assertTrue((dst / 'runtime' / 'c.c').is_file())
            self.assertFalse((dst / 'runtime' / 'stale.c').exists())
            self.assertFalse((dst / '.git').exists())

    def test_cache_is_emptied_when_compiler_changes_or_a_setup_stopped(self):
        with tempfile.TemporaryDirectory() as temporary:
            cache = Path(temporary) / 'cache'
            with patch.object(B, 'compiler_identity', return_value='gcc 13\n'), patch.object(B, 'say'):
                B.open_cache(cache).close()
                (cache / 'work').mkdir()
                (cache / 'work' / 'kept.o').write_bytes(b'o')
                B.open_cache(cache).close()
                self.assertTrue((cache / 'work' / 'kept.o').exists())  # same compiler: reused
                (cache / 'work' / 'BUILD_IN_PROGRESS').write_bytes(b'')
                B.open_cache(cache).close()
                self.assertFalse((cache / 'work').exists())  # stopped midway: start over
                (cache / 'work').mkdir()
            with patch.object(B, 'compiler_identity', return_value='gcc 14\n'), patch.object(B, 'say'):
                B.open_cache(cache).close()
                self.assertFalse((cache / 'work').exists())  # new compiler: start over

    def test_foreign_folder_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            (Path(temporary) / 'photo.jpg').write_bytes(b'x')
            with patch.object(B, 'compiler_identity', return_value='gcc\n'), self.assertRaises(SystemExit):
                B.open_cache(Path(temporary))

    def test_cached_build_uses_the_cache_copy_and_workspace(self):
        seen = []
        with patch.object(B, 'run_with_heartbeat', side_effect=lambda command, *a, **k: seen.append(command) or 0), \
             patch.object(B, 'say'):
            B.compile_package(Path('devboot'), Path('final'), Path('cache/ndsrecomp'), 16, 16, linux=True,
                              repo=Path('cache/repo'), workspace=Path('cache/work'))
        command = seen[0]
        self.assertEqual(Path(command[2]), Path('cache/repo/tools/build_private_dev_boot.py'))
        self.assertEqual(command[command.index('--workspace') + 1], str(Path('cache/work')))


class Heartbeat(unittest.TestCase):
    def test_progress_mark_from_make_or_ninja_log(self):
        with tempfile.TemporaryDirectory() as temporary:
            log = Path(temporary) / 'build.log'
            self.assertEqual(B.compile_progress(log), '')  # not written yet
            log.write_text('[ 12%] Building C object a.o\n[ 96%] Building C object b.o\nwarning: x\n')
            self.assertEqual(B.compile_progress(log), '96%')
            log.write_text('[811/1160] Building C object a.o\n[812/1160] Building C object b.o\n')
            self.assertEqual(B.compile_progress(log), '812/1160')

    def test_long_step_says_it_is_still_working(self):
        with tempfile.TemporaryDirectory() as temporary:
            log = Path(temporary) / 'build.log'
            log.write_text('[ 96%] Building C object b.o\n')
            out = io.StringIO()
            with patch('sys.stdout', out):
                code = B.run_with_heartbeat([sys.executable, '-c', 'import time; time.sleep(2.5)'],
                                            'compiling', log, every=1)
        self.assertEqual(code, 0)
        lines = [line for line in out.getvalue().splitlines() if 'still compiling' in line]
        self.assertGreaterEqual(len(lines), 1)
        self.assertIn('min so far, at 96%', lines[0])

    def test_exit_code_is_returned(self):
        out = io.StringIO()
        with patch('sys.stdout', out):
            self.assertEqual(B.run_with_heartbeat([sys.executable, '-c', 'raise SystemExit(3)'], 'compiling'), 3)
        self.assertEqual(out.getvalue(), '')  # a quick step prints nothing extra


class CMakeOptions(unittest.TestCase):
    def build(self, extra, parts_present=True, bank_parts=0):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / 'DevBoot'; root.mkdir()
            package = root / 'startup-authored'; package.mkdir()
            (package / 'preparation.json').write_text('{}')
            for name, data in prepared_build_inputs().items():
                (package / name).write_bytes(data)
            if parts_present:
                for name in S.part_names(4):
                    (package / name).write_bytes(b'/* authored part */\n')
            if bank_parts:
                (package / 'copy_cpu0_244.c').write_bytes(b'/* authored bank */\n')
                for name in S.part_names(bank_parts, 'copy_cpu0_244'):
                    (package / name).write_bytes(b'/* authored part */\n')
            cmake = root / 'authored-cmake'; cmake.write_text('not executed')
            commands = []

            def compile(command, **kwargs):
                commands.append(command)
                if '--build' in command:
                    build = Path(command[command.index('--build') + 1])
                    executable = build / ('Debug/ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')
                    executable.parent.mkdir(parents=True, exist_ok=True)
                    executable.write_bytes(b'AUTHORED MOCK, NEVER RUN')
                return SimpleNamespace(returncode=0)
            argv = ['build_private_dev_boot.py', '--package', str(package), '--source', str(root / 'tools'),
                    '--private-root', str(root), '--cmake', str(cmake), '--label', 'native-build-01'] + extra
            mock = {'compiled_sha256': 'authored-mock'}
            with patch.object(sys, 'argv', argv), patch.object(builder, 'mixer_identity', return_value=mock), \
                 patch.object(builder, 'video_identity', return_value=mock), \
                 patch.object(builder, 'soft3d_identity', return_value=mock), \
                 patch.object(builder.subprocess, 'run', side_effect=compile):
                self.assertEqual(builder.main(), 0)
            record = json.loads((package / 'native-build-01' / 'build.json').read_text())
            return commands[-2], commands[-1], record

    def test_default_is_the_one_file_and_two_jobs(self):
        configure, build, record = self.build([])
        self.assertIn('-DIVALICE_DEV_BOOT_CPU0_PARTS:STRING=0', configure)
        self.assertIn('-DIVALICE_DEV_BOOT_SPLIT_BANKS:STRING=', configure)  # explicit empty: old cache cleared
        self.assertIn('-DIVALICE_DEV_BOOT_GENERATED_OPT:STRING=', configure)
        self.assertNotIn('generated_opt', record)
        self.assertEqual(build[-2:], ['--parallel', '2'])
        self.assertNotIn('cpu0_parts', record)
        self.assertNotIn('split_banks', record)

    def test_generated_opt_reaches_cmake(self):
        configure, _, record = self.build(['--generated-opt=-O1'])
        self.assertIn('-DIVALICE_DEV_BOOT_GENERATED_OPT:STRING=-O1', configure)
        self.assertEqual(record['generated_opt'], '-O1')

    def test_split_copy_banks_reach_cmake(self):
        configure, _, record = self.build(['--split-bank', 'copy_cpu0_244=3'], bank_parts=3)
        self.assertIn('-DIVALICE_DEV_BOOT_SPLIT_BANKS:STRING=copy_cpu0_244=3', configure)
        self.assertEqual(record['split_banks'], ['copy_cpu0_244=3'])
        with self.assertRaises(ValueError):
            self.build(['--split-bank', 'copy_cpu0_244=4'], bank_parts=3)  # a part is missing

    def test_parts_and_jobs_reach_cmake(self):
        configure, build, record = self.build(['--cpu0-parts', '4', '--jobs', '16'])
        self.assertIn('-DIVALICE_DEV_BOOT_CPU0_PARTS:STRING=4', configure)
        self.assertEqual(build[-2:], ['--parallel', '16'])
        self.assertEqual(record['cpu0_parts'], 4)

    def test_missing_parts_are_refused_before_compiling(self):
        with self.assertRaises(ValueError):
            self.build(['--cpu0-parts', '4'], parts_present=False)

    def test_bad_counts_are_refused(self):
        for extra in (['--cpu0-parts', '1'], ['--cpu0-parts', '65'], ['--jobs', '0'],
                      ['--cpu0-parts', '4', '--cpu0-shards', '2'], ['--split-bank', 'authored_cpu0=4'],
                      ['--split-bank', 'copy_cpu0_1=1'], ['--generated-opt=-O9'], ['--split-bank', 'copy_cpu0_1=2', '--split-bank', 'copy_cpu0_1=3']):
            with patch.object(sys, 'argv', ['build_private_dev_boot.py', '--package', 'p', '--source', 's'] + extra), \
                 patch('sys.stderr', io.StringIO()), self.assertRaises(SystemExit):
                builder.main()


if __name__ == '__main__':
    unittest.main()
