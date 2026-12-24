"""How tools/build_from_rom.py and tools/build_private_dev_boot.py compile the ARM9 body on Linux:
as the recipe's equal parts with several compilers at once, plus the "still compiling" line.
Mocked compiler and authored text only: no ROM, no generated game code, nothing is compiled."""
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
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


def tree(folder):
    return {str(path.relative_to(folder)): path.read_bytes() if path.is_file() else None for path in folder.rglob('*')}


class VersionChange(unittest.TestCase):
    """One cache, several versions: the real cache steps and the real package builder, with a mocked compiler."""
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.cache, self.said, self.setups = self.root / 'cache', [], 0
        self.mirror = self.cache / 'work' / 'source'
        # A player's folder beside the cache: it must never change.
        (self.root / 'saves').mkdir()
        (self.root / 'saves' / 'current.bin').write_bytes(b'save')

    def setup_version(self, banks, tidy=True):
        self.setups += 1
        devboot = self.root / ('install-%d' % self.setups) / 'DevBoot'
        package = devboot / 'startup'
        package.mkdir(parents=True)
        package.joinpath('preparation.json').write_text('{}')
        for name, data in prepared_build_inputs().items():
            (package / name).write_bytes(data)
        for bank in banks:
            (package / (bank + '.h')).write_bytes(('/* %s */\n' % bank).encode())
            (package / (bank + '.c')).write_bytes(('#include "%s.h"\n' % bank).encode())

        def compile(command, **_):
            if '--build' in command:
                target = Path(command[command.index('--build') + 1]) / (
                    'Release/ivalice_dev_boot.exe' if os.name == 'nt' else 'ivalice_dev_boot')
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(b'mock executable; nothing is executed')
            return SimpleNamespace(returncode=0)
        cmake = self.root / 'cmake'
        cmake.write_bytes(b'mock')
        mock = {'compiled_sha256': 'authored-mock'}
        argv = ['build_private_dev_boot.py', '--package', str(package), '--source', str(self.root / 'translator'),
                '--private-root', str(devboot), '--cmake', str(cmake), '--label', 'native-build-01',
                '--configuration', 'Release', '--workspace', str(self.cache / 'work')]
        with patch.object(B, 'compiler_identity', return_value='gcc 13\n'), \
             patch.object(B, 'say', side_effect=lambda *a: self.said.append(' '.join(map(str, a)))), \
             patch.object(sys, 'argv', argv), patch.object(builder, 'mixer_identity', return_value=mock), \
             patch.object(builder, 'video_identity', return_value=mock), \
             patch.object(builder, 'soft3d_identity', return_value=mock), \
             patch.object(builder.subprocess, 'run', side_effect=compile):
            handle = B.open_cache(self.cache)
            try:
                if tidy:
                    B.tidy_cache(self.cache, package)
                self.assertEqual(builder.main(), 0)
            finally:
                handle.close()
        self.assertEqual((self.root / 'saves' / 'current.bin').read_bytes(), b'save')

    def test_an_older_version_and_a_dropped_bank_only_lose_the_files_they_do_not_have(self):
        self.setup_version(['copy_cpu0_1', 'copy_cpu0_2'])
        kept = self.mirror / 'copy_cpu0_1.c'
        os.utime(kept, (1_000_000_000, 1_000_000_000))
        with self.assertRaisesRegex(ValueError, 'cleanup required.*copy_cpu0_2.h'):
            self.setup_version(['copy_cpu0_1'], tidy=False)  # what stopped Setup before
        self.said.clear()
        self.setup_version(['copy_cpu0_1'])
        self.assertFalse((self.mirror / 'copy_cpu0_2.h').exists() or (self.mirror / 'copy_cpu0_2.c').exists())
        self.assertEqual(kept.stat().st_mtime, 1_000_000_000)  # not written again: not compiled again
        self.assertIn('setup cache: removed 2 file(s) of another version', self.said)
        # And back to the newer one.
        self.setup_version(['copy_cpu0_1', 'copy_cpu0_2'])
        self.assertTrue((self.mirror / 'copy_cpu0_2.h').is_file())
        self.assertEqual(kept.stat().st_mtime, 1_000_000_000)

    def test_the_same_version_again_changes_nothing(self):
        self.setup_version(['copy_cpu0_1'])
        times = {path.name: path.stat().st_mtime_ns for path in self.mirror.iterdir()}
        self.said.clear()
        self.setup_version(['copy_cpu0_1'])
        self.assertEqual({path.name: path.stat().st_mtime_ns for path in self.mirror.iterdir()}, times)
        self.assertEqual([line for line in self.said if 'removed' in line or 'scratch' in line], [])

    def test_something_unknown_in_the_copy_starts_the_cache_afresh(self):
        self.setup_version(['copy_cpu0_1'])
        (self.mirror / 'folder').mkdir()
        (self.cache / 'work' / 'old.o').write_bytes(b'o')
        self.said.clear()
        self.setup_version(['copy_cpu0_1'])
        self.assertFalse((self.cache / 'work' / 'old.o').exists())
        self.assertEqual(sum('starting from scratch' in line for line in self.said), 1)
        self.said.clear()
        self.setup_version(['copy_cpu0_1'])  # and is used again after that
        self.assertFalse([line for line in self.said if 'scratch' in line])

    def test_a_linked_work_folder_is_refused_and_not_followed(self):
        self.setup_version(['copy_cpu0_1'])
        other = self.root / 'other'
        (self.cache / 'work').rename(other)
        try:
            (self.cache / 'work').symlink_to(other, target_is_directory=True)
        except OSError:
            self.skipTest('this system does not allow links')
        before = tree(other)
        with self.assertRaisesRegex(SystemExit, 'is a link to another folder'):
            self.setup_version(['copy_cpu0_1'])
        self.assertEqual(tree(other), before)


@unittest.skipIf(os.name == 'nt' or not shutil.which('bash'), 'setup.sh runs on Linux')
class StoppedSetup(unittest.TestCase):
    """What the player reads when Setup stops (why_stopped in tools/launcher/linux/setup.sh)."""
    def reason(self, log, compile='', ours=True, cache=True, code=1, work=()):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            label = root / 'build' / 'DevBoot' / 'startup-1' / 'native-build-01'
            label.mkdir(parents=True)
            (label / 'build.log').write_text(compile)
            (root / 'log').write_text(log)
            (root / 'cache').mkdir()
            if ours:
                (root / 'cache' / B.CACHE_MARKER).write_text('x')
            for name in work:
                (root / 'cache' / 'work' / name).mkdir(parents=True)
            script = (ROOT / 'tools' / 'launcher' / 'linux' / 'setup.sh').read_text()
            start = script.index('why_stopped() {')
            body = script[start:script.index('\n}\n', start) + 3]
            result = subprocess.run(['bash', '-euo', 'pipefail', '-c', "say() { printf '%s\\n' \"$*\"; }\n" + body +
                                     'why_stopped "$1" "$2" "$3" "$4"', 'x', str(root / 'log'), str(root / 'build'),
                                     str(root / 'cache') if cache else '', str(code)], capture_output=True, text=True)
            self.assertEqual((result.returncode, result.stderr), (0, ''))
            return result.stdout.replace(str(root), 'ROOT')

    def test_the_reason_and_what_to_do(self):
        text = self.reason('Traceback (most recent call last):\nValueError: missing current prepared build input: a.h\n'
                           'compile failed; see build.log\n')
        self.assertIn('Reason: missing current prepared build input: a.h\n', text)
        self.assertIn('ROOT/cache\n', text)
        self.assertIn('not your game or saves', text)
        self.assertNotIn('ROOT/cache', self.reason('failed\n', cache=False))
        self.assertIn('Reason: a.c:3: error: x\n', self.reason('compile failed\n', 'gcc\na.c:3: error: x\n').replace('ROOT', ''))
        self.assertIn('Reason: not known', self.reason(''))

    def test_a_full_disk(self):
        for text in (self.reason('OSError: [Errno 28] No space left on device\n'),
                     self.reason('compile failed\n', 'as: x.o: No space left on device\n')):
            self.assertIn('Reason: the disk is full.', text)

    def test_a_build_stopped_from_outside(self):
        outside = 'Reason: the build was stopped from outside.'
        kept, again = 'Files that are already compiled are kept', 'It then compiles everything again'
        one = 'x86_64-linux-gnu-g++: fatal error: Killed signal terminated program cc1plus\ncompilation terminated.\n'
        text = self.reason('compiling\ncompile failed; see build.log\n', one, work=['build'])  # one compiler: work/ stays usable
        self.assertIn(outside, text)
        self.assertIn(kept, text)
        for code in (129, 130, 137, 143):  # the whole build: the marker of an unfinished build is still there
            text = self.reason('compiling\n', code=code, work=['build', 'BUILD_IN_PROGRESS'])
            self.assertIn(outside, text)
            self.assertIn(again, text)
            self.assertNotIn(kept, text)
        text = self.reason('translated 50/359 banks\n', code=137)  # nothing compiled yet
        self.assertIn(outside, text)
        self.assertNotIn(kept, text)
        self.assertNotIn(again, text)
        for text in (self.reason('compile failed\n', 'a.c:3: error: x\n', work=['build']), self.reason('failed\n', code=139),
                     self.reason('failed\n', 'gcc: fatal error: Segmentation fault signal terminated program cc1\n')):
            self.assertNotIn(outside, text)

    def test_a_folder_setup_did_not_make_is_never_named_for_deleting(self):
        text = self.reason('the folder X holds files that are not from Setup, so it was left alone. Move them '
                           'somewhere else and run Setup again\n', ours=False)
        self.assertIn('Reason: the folder X holds', text)
        self.assertNotIn('delete', text)
        self.assertNotIn('delete', self.reason('some other failure\n', ours=False))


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
                (cache / 'work' / 'MANAGED_BY_IVALICE').write_bytes(builder.MARKER)
                (cache / 'work' / 'kept.o').write_bytes(b'o')
                B.open_cache(cache).close()
                self.assertTrue((cache / 'work' / 'kept.o').exists())  # same compiler: reused
                (cache / 'work' / 'BUILD_IN_PROGRESS').write_bytes(b'')
                B.open_cache(cache).close()
                self.assertFalse((cache / 'work').exists())  # stopped midway: start over
                (cache / 'work').mkdir()
                B.open_cache(cache).close()
                self.assertFalse((cache / 'work').exists())  # stopped before the first file: start over
                (cache / 'work').mkdir()
                (cache / 'work' / 'MANAGED_BY_IVALICE').write_bytes(builder.MARKER)
            with patch.object(B, 'compiler_identity', return_value='gcc 14\n'), patch.object(B, 'say'):
                B.open_cache(cache).close()
                self.assertFalse((cache / 'work').exists())  # new compiler: start over

    def test_foreign_folder_is_refused(self):
        with tempfile.TemporaryDirectory() as temporary:
            (Path(temporary) / 'photo.jpg').write_bytes(b'x')
            (Path(temporary) / 'work' / 'source').mkdir(parents=True)
            (Path(temporary) / 'work' / 'source' / 'mine.h').write_bytes(b'mine')
            before = tree(Path(temporary))
            with patch.object(B, 'compiler_identity', return_value='gcc\n'), \
                 self.assertRaisesRegex(SystemExit, 'not from Setup.*run Setup again'):
                B.open_cache(Path(temporary))
            self.assertEqual(tree(Path(temporary)), before)  # nothing added, changed or removed

    def test_stopped_while_emptying_starts_over_again(self):
        with tempfile.TemporaryDirectory() as temporary:
            cache = Path(temporary) / 'cache'
            with patch.object(B, 'compiler_identity', return_value='gcc 13\n'), patch.object(B, 'say'):
                B.open_cache(cache).close()
                (cache / 'work').mkdir()
                for name in ('BUILD_IN_PROGRESS', 'MANAGED_BY_IVALICE', 'half.o'):
                    (cache / 'work' / name).write_bytes(b'')

                def stopped(folder, ignore_errors):
                    (folder / 'BUILD_IN_PROGRESS').unlink()  # the sign of the first interruption is gone already
                    raise KeyboardInterrupt
                with patch.object(B.shutil, 'rmtree', stopped), self.assertRaises(KeyboardInterrupt):
                    B.open_cache(cache)
                self.assertTrue((cache / 'work' / 'half.o').exists())
                B.open_cache(cache).close()
                self.assertFalse((cache / 'work').exists())

    def test_a_folder_that_cannot_be_emptied_says_what_to_do(self):
        with tempfile.TemporaryDirectory() as temporary:
            cache = Path(temporary) / 'cache'
            with patch.object(B, 'compiler_identity', return_value='gcc 13\n'), patch.object(B, 'say'), \
                 patch.object(B.shutil, 'rmtree'):
                B.open_cache(cache).close()
                (cache / 'work').mkdir()
                with self.assertRaisesRegex(SystemExit, 'could not be emptied. Delete it and run Setup again'):
                    B.open_cache(cache)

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
