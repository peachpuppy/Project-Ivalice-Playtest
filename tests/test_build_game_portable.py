"""The portable build keeps an object file only when its command, source and headers are unchanged.
Authored files and a stand-in compiler; no game data and no real toolchain."""
import contextlib
import errno
import hashlib
import importlib.util
import io
import json
import ntpath
import os
import stat
import subprocess
from pathlib import Path, PureWindowsPath
import sys
import tempfile
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('build_game_portable', ROOT / 'tools' / 'build_game_portable.py')
BUILD = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BUILD)

# Copies the source with each `#include "x"` replaced by the header's text, lists what it read as
# clang does (-MF) and notes every call. As the linker it joins the objects.
# Each call leaves a file of its own: when two compilers added a line to one shared list at the same moment,
# Windows sometimes kept only one of the lines, and a correct build looked like a skipped file.
COMPILER = r'''
import re, sys, tempfile
from pathlib import Path
args = sys.argv[1:]
out = Path(args[args.index('-o') + 1])
if args[0] == 'link':
    out.write_text(''.join(Path(x).read_text() for x in args[1:args.index('-o')]))
    raise SystemExit
src, read = Path(args[args.index('-c') + 1]), []
def text(path):
    read.append(path)
    return re.sub(r'#include "(.*?)"', lambda m: text(path.parent / m.group(1)), path.read_text())
out.write_text(text(src))
name = lambda p: p.as_posix().replace(' ', '\\ ')
if '-MF' in args:
    Path(args[args.index('-MF') + 1]).write_text('obj: ' + ' \\\n  '.join(map(name, read)) + '\n', encoding='utf-8')
with tempfile.NamedTemporaryFile('w', dir=args[args.index('--calls') + 1], delete=False) as note:
    note.write(src.name)
'''


class CompileOrder(unittest.TestCase):
    def queue(self, platform, count, position=None, workers=16):
        jobs = [{'src': 'part%d.c' % i, 'size': i} for i in range(count)]
        if position is not None:
            jobs[-position - 1]['src'] = '{repo}/runtime/dev_window_win32.cpp'
        original = [dict(job) for job in jobs]
        result = BUILD.compile_order(jobs, lambda job: job['size'], platform, workers)
        self.assertEqual(jobs, original)
        return jobs[::-1], result

    def test_only_late_viewer_moves_after_hundred_largest(self):
        expected, actual = self.queue('nt', 120, 115)
        expected.insert(100, expected.pop(115))
        self.assertEqual(list(map(id, actual)), list(map(id, expected)))

    def test_viewer_is_last_in_smallest_queue_that_can_change(self):
        jobs = [{'src': 'tiny%d.c' % i} for i in range(101)]
        jobs.append({'src': '{repo}/runtime/dev_window_win32.cpp'})
        expected = jobs[:100] + [jobs[101], jobs[100]]
        self.assertEqual(BUILD.compile_order(jobs, lambda job: 1, 'nt', 16), expected)

    def test_unchanged_size_order(self):
        for args in [('posix', 120, 115), ('nt', 120, 3), ('nt', 120, 99), ('nt', 120, 100),
                     ('nt', 101, 100), ('nt', 50, 49), ('nt', 0)]:
            with self.subTest(args=args):
                expected, actual = self.queue(*args)
                self.assertEqual(actual, expected)

    def test_no_matching_source_keeps_stable_ties(self):
        jobs = [{'src': 'tiny%d.c' % i} for i in range(101)]
        jobs.extend([{'src': '{repo}/other/display.cpp'}, {'src': '{repo}/sample/Display.cpp'},
                     {'src': 'extra.c', 'argv': [BUILD.WINDOWS_VIEWER]}])
        expected = jobs[:]
        self.assertEqual(BUILD.compile_order(jobs, lambda job: 1, 'nt', 16), expected)

    def test_other_worker_counts_never_promote(self):
        for workers in (1, 2, 4, 8, 12, 15, 17, 24, 32):
            with self.subTest(workers=workers):
                stock, actual = self.queue('nt', 102, 101, workers)
                self.assertEqual(actual, stock)

    def test_full_queue_preserves_every_other_job_and_tie(self):
        # Synthetic sizes put the viewer at rank 501 as in the 1,159-job reference run.
        jobs = [{'src': 'part%d.c' % i, 'size': 3 if i < 500 else 1} for i in range(1159)]
        jobs[1144] = {'src': '{repo}/runtime/dev_window_win32.cpp', 'size': 2}
        original = list(map(id, jobs))
        stock = original[:500] + [original[1144]] + original[500:1144] + original[1145:]
        for platform, workers in [('nt', 15), ('nt', 16), ('nt', 17), ('posix', 16)]:
            with self.subTest(platform=platform, workers=workers):
                expected = stock.copy()
                if (platform, workers) == ('nt', 16):
                    expected.insert(100, expected.pop(500))
                actual = BUILD.compile_order(jobs, lambda job: job['size'], platform, workers)
                self.assertEqual(list(map(id, actual)), expected)
                self.assertEqual(list(map(id, jobs)), original)


class WithoutLauncher(unittest.TestCase):
    """The wish for full speed has to reach the compiler itself, not the small program that starts it."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.programs = Path(folder.name)
        for name in ('clang.exe', 'clang++.exe', 'clang-23.exe', 'clang-tidy.exe', 'llvm-ar.exe'):
            (self.programs / name).write_bytes(b'')

    def command(self, name):
        return BUILD.without_launcher([str(self.programs / name), '-c', 'x.c'])

    def test_c_and_cpp(self):
        compiler = str(self.programs / 'clang-23.exe')
        self.assertEqual(self.command('clang.exe'), [compiler, '-c', 'x.c'])
        self.assertEqual(self.command('clang++.exe'), [compiler, '--driver-mode=g++', '-c', 'x.c'])

    def test_other_programs_are_left_alone(self):
        self.assertEqual(self.command('llvm-ar.exe')[0], str(self.programs / 'llvm-ar.exe'))

    def test_two_compiler_versions_keep_the_launcher(self):
        (self.programs / 'clang-24.exe').write_bytes(b'')
        self.assertEqual(self.command('clang.exe')[0], str(self.programs / 'clang.exe'))


class DependencyFile(unittest.TestCase):
    def test_names(self):
        self.assertEqual(BUILD.dependencies('C:/b/x.obj: C:/a\\ b/x.c \\\n  C:/a\\ b/r\\x.h \\\r\n D:/$$1/\\#y.h\n\nC:/z.h:\n'),
                         ['C:/a b/x.c', 'C:/a b/r\\x.h', 'D:/$1/#y.h'])
        self.assertEqual(BUILD.dependencies(''), [])


class Rebuild(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = Path(folder.name) / 'with space'
        for name in ('repo/runtime', 'package', 'toolchain/bin', 'upstream', 'calls'):
            (self.top / name).mkdir(parents=True)
        (self.top / 'toolchain/bin' / ('clang.exe' if os.name == 'nt' else 'clang')).write_text('')
        (self.top / 'compiler.py').write_text(COMPILER)
        self.files = {'repo/runtime/a.cpp': 'A #include "one.hpp" ', 'repo/runtime/b.cpp': 'B ',
                      'repo/runtime/one.hpp': '1 #include "two.hpp"', 'repo/runtime/two.hpp': '2', 'package/bank.c': 'BANK '}
        for name, text in self.files.items():
            (self.top / name).write_text(text)
        jobs = []
        for src in ('{repo}/runtime/a.cpp', '{repo}/runtime/b.cpp', '{package}/bank.c'):
            out = '{build}/obj/' + Path(src).name + '.obj'
            jobs.append({'src': src, 'out': out, 'argv': [sys.executable, '-B', str(self.top / 'compiler.py'), '-o', out,
                                                         '--calls', str(self.top / 'calls'), '-c', src]})
        self.plan = {'format': 1, 'toolchain': 'stand-in', 'target': 'game.exe', 'stage': [], 'archive': [], 'compile': jobs,
                     'link': {'rsp': [], 'argv': [sys.executable, '-B', str(self.top / 'compiler.py'), 'link'] +
                              [job['out'] for job in jobs] + ['-o', '{build}/game.exe']}}
        (self.top / 'plan.json').write_text(json.dumps(self.plan))
        old = BUILD.REPO
        BUILD.REPO = self.top / 'repo'
        self.addCleanup(setattr, BUILD, 'REPO', old)

    def compiled_files(self):
        """The sources the stand-in compiler was called for since the last build() started."""
        return sorted(note.read_text() for note in (self.top / 'calls').iterdir())

    def build(self, package=None, jobs=2):
        """-> (files compiled, text of the finished program)"""
        package = package or self.top / 'package'
        for note in (self.top / 'calls').iterdir():
            note.unlink()
        with contextlib.redirect_stdout(io.StringIO()):
            BUILD.main(['--package', str(package), '--upstream', str(self.top / 'upstream'), '--toolchain',
                        str(self.top / 'toolchain'), '--build', str(self.top / 'build'), '--plan', str(self.top / 'plan.json'),
                        '--jobs', str(jobs)])
        return self.compiled_files(), (package / 'native-build-01/game.exe').read_text()

    def test_copy_failure_does_not_publish_a_partial_player(self):
        final = self.top / 'package/native-build-01'

        def disk_full(source, destination):
            Path(destination).write_bytes(b'x')
            raise OSError(errno.ENOSPC, 'Simulated full disk')

        with patch.object(BUILD.shutil, 'copy2', disk_full), self.assertRaises(OSError):
            self.build()
        self.assertFalse((final / 'game.exe').exists())
        self.assertFalse((final / 'build-portable.json').exists())
        self.assertEqual(self.build()[1], 'A 1 2 B BANK ')

    def test_interrupted_rebuild_keeps_previous_player_and_receipt(self):
        self.build()
        final = self.top / 'package/native-build-01'
        before = {item.name: item.read_bytes() for item in final.iterdir()}
        (self.top / 'repo/runtime/b.cpp').write_text('C ')

        def interrupt(source, destination):
            Path(destination).write_bytes(b'partial')
            raise KeyboardInterrupt

        with patch.object(BUILD.shutil, 'copy2', interrupt), self.assertRaises(KeyboardInterrupt):
            self.build()
        self.assertEqual({item.name: item.read_bytes() for item in final.iterdir()}, before)
        self.assertEqual(self.build()[1], 'A 1 2 C BANK ')

    def test_incomplete_copy_cannot_receive_a_good_receipt(self):
        def partial(source, destination):
            Path(destination).write_bytes(b'partial')

        with patch.object(BUILD.shutil, 'copy2', partial), self.assertRaises(OSError):
            self.build()
        self.assertFalse((self.top / 'package/native-build-01/game.exe').exists())

    def test_receipt_write_failure_leaves_no_discoverable_player(self):
        write_text = Path.write_text

        def disk_full(path, *args, **kwargs):
            if path.name == 'build-portable.json':
                raise OSError(errno.ENOSPC, 'Simulated full disk writing receipt')
            return write_text(path, *args, **kwargs)

        with patch.object(Path, 'write_text', disk_full), self.assertRaises(OSError):
            self.build()
        self.assertFalse((self.top / 'package/native-build-01/game.exe').exists())

    def test_install_path_with_spaces_and_non_ascii(self):
        package = self.top / 'install [2] \u0141\u00e9'
        package.mkdir()
        (package / 'bank.c').write_text('BANK ')
        self.assertEqual(self.build(package)[1], 'A 1 2 B BANK ')
        final = package / 'native-build-01'
        player = (final / 'game.exe').read_bytes()
        receipt = json.loads((final / 'build-portable.json').read_text())
        self.assertEqual(receipt['executable_sha256'], hashlib.sha256(player).hexdigest())

    @unittest.skipUnless(os.name == 'nt', 'Windows permissions')
    def test_installed_player_has_the_permissions_of_the_package_folder(self):
        """Setup may run as administrator. The game must still start for the normal user afterwards."""
        package = self.top / 'package'

        def permissions(path):
            listing = subprocess.run(['icacls', path.name], cwd=path.parent, capture_output=True, check=True).stdout
            return listing.replace(os.fsencode(path.name), b'').split()

        everyone = '*S-1-1-0:(OI)(CI)RX'  # a right that only this test's package folder has
        subprocess.run(['icacls', str(package), '/grant', everyone], capture_output=True, check=True)
        ordinary = package / 'ordinary.txt'
        ordinary.write_text('')
        self.build()
        for name in ('game.exe', 'build-portable.json'):
            self.assertEqual(permissions(package / 'native-build-01' / name), permissions(ordinary))

    def test_redirected_output_rejected_before_compile(self):
        final = self.top / 'package/native-build-01'
        final.mkdir()
        original = Path.lstat

        def junction(path, *args, **kwargs):
            if path == final:
                return SimpleNamespace(st_mode=stat.S_IFDIR, st_file_attributes=stat.FILE_ATTRIBUTE_REPARSE_POINT)
            return original(path, *args, **kwargs)

        with patch.object(Path, 'lstat', junction), self.assertRaisesRegex(SystemExit, 'direct output directory'):
            self.build()
        self.assertFalse(list(final.iterdir()))
        self.assertEqual(self.compiled_files(), [])

    @unittest.skipUnless(os.name == 'nt', 'only Windows refuses to rename a folder with an open file in it')
    def test_program_held_open_for_a_moment_is_still_installed(self):
        """Antivirus programs open a new program to look at it, just when Setup wants to publish its folder."""
        copy = BUILD.shutil.copy2
        letting_go = []

        def copy_and_hold(source, destination):
            copy(source, destination)
            held = open(destination, 'rb')
            letting_go.append(threading.Timer(1, held.close))
            letting_go[0].start()

        with patch.object(BUILD.shutil, 'copy2', copy_and_hold):
            self.assertEqual(self.build()[1], 'A 1 2 B BANK ')
        letting_go[0].join()

    @unittest.skipUnless(os.name == 'nt', 'only Windows refuses to rename a folder with an open file in it')
    def test_program_held_open_for_good_is_an_error(self):
        folder = self.top / 'ready'
        folder.mkdir()
        with open(folder / 'game.exe', 'wb'), self.assertRaises(PermissionError):
            BUILD.rename_when_free(folder, self.top / 'final', seconds=0.5)
        self.assertTrue((folder / 'game.exe').is_file())

    def test_unexpected_output_created_during_copy_is_left_alone(self):
        final = self.top / 'package/native-build-01'
        original = BUILD.shutil.copy2

        def another_install(source, destination):
            final.mkdir()
            (final / 'game.exe').write_bytes(b'other')
            return original(source, destination)

        with patch.object(BUILD.shutil, 'copy2', another_install), self.assertRaisesRegex(SystemExit, 'folder changed'):
            self.build()
        self.assertEqual((final / 'game.exe').read_bytes(), b'other')
        self.assertFalse((final / 'build-portable.json').exists())

    def test_locked_rebuild_receipt_reports_the_installed_player(self):
        self.build()
        final = self.top / 'package/native-build-01'
        previous = (final / 'build-portable.json').read_bytes()
        (self.top / 'repo/runtime/b.cpp').write_text('C ')
        replace = Path.replace

        def locked(src, dst):
            if dst == final / 'build-portable.json':
                raise PermissionError('Simulated locked receipt')
            return replace(src, dst)

        with patch.object(Path, 'replace', locked), self.assertRaisesRegex(SystemExit, 'player was installed'):
            self.build()
        self.assertEqual((final / 'game.exe').read_text(), 'A 1 2 C BANK ')
        self.assertEqual((final / 'build-portable.json').read_bytes(), previous)
        self.build()
        updated = json.loads((final / 'build-portable.json').read_text())
        self.assertEqual(updated['executable_sha256'], hashlib.sha256((final / 'game.exe').read_bytes()).hexdigest())

    def test_receipt_identifies_the_plan_used_at_startup(self):
        plan = self.top / 'plan.json'
        used = hashlib.sha256(plan.read_bytes()).hexdigest()
        run = BUILD.run

        def changed(*args, **kwargs):
            if 'link' in args[0]:
                plan.write_text('{}')
            return run(*args, **kwargs)

        with patch.object(BUILD, 'run', changed):
            self.build()
        self.assertEqual(plan.read_text(), '{}')
        receipt = json.loads((self.top / 'package/native-build-01/build-portable.json').read_text())
        self.assertEqual(receipt['plan_sha256'], used)

    def test_header_under_unicode_spaces_still_invalidates_its_object(self):
        repo = self.top / 'source\u00a0tree\u3000copy'
        (repo / 'runtime').mkdir(parents=True)
        for name in ('a.cpp', 'b.cpp', 'one.hpp', 'two.hpp'):
            (repo / 'runtime' / name).write_text(self.files['repo/runtime/' + name])
        BUILD.REPO = repo
        self.assertEqual(self.build()[1], 'A 1 2 B BANK ')
        self.assertEqual(self.build()[0], [])
        (repo / 'runtime/two.hpp').write_text('3')
        self.assertEqual(self.build(), (['a.cpp'], 'A 1 3 B BANK '))
        self.assertEqual(self.build()[0], [])

    def test_incomplete_header_records_are_not_cache_hits(self):
        self.build()
        stamps = self.top / 'build/stamps'
        for path in stamps.glob('*.txt'):
            stamp = json.loads(path.read_text())
            if any(name.endswith('two.hpp') for name in stamp['files']):
                break
        else:
            self.fail('no recorded header for a.cpp')
        for files in ({str(self.top / 'missing.hpp'): None}, {}):
            with self.subTest(files=files):
                stamp['files'] = files
                path.write_text(json.dumps(stamp))
                self.assertEqual(self.build()[0], ['a.cpp'])
                self.assertEqual(self.build()[0], [])

    def test_header_change_reaches_the_program(self):
        self.assertEqual(self.build(), (['a.cpp', 'b.cpp', 'bank.c'], 'A 1 2 B BANK '))
        self.assertEqual(self.build(), ([], 'A 1 2 B BANK '))
        (self.top / 'repo/runtime/two.hpp').write_text('3')  # included by a header, not by the source itself
        self.assertEqual(self.build(), (['a.cpp'], 'A 1 3 B BANK '))
        self.assertEqual(self.build(), ([], 'A 1 3 B BANK '))
        (self.top / 'repo/runtime/b.cpp').write_text('C ')
        self.assertEqual(self.build(), (['b.cpp'], 'A 1 3 C BANK '))

    def test_header_that_went_away(self):
        self.build()
        (self.top / 'repo/runtime/two.hpp').unlink()
        with self.assertRaises(SystemExit):
            self.build()

    def test_stamps_of_older_versions(self):
        self.build()
        for stamp in (self.top / 'build/stamps').glob('*.txt'):
            stamp.write_text(json.loads(stamp.read_text())['key'])  # what v0.4.6 wrote
        (self.top / 'repo/runtime/two.hpp').write_text('3')
        self.assertEqual(self.build(), (['a.cpp', 'b.cpp'], 'A 1 3 B BANK '))  # the generated bank is kept

    def test_broken_stamp(self):
        self.build()
        for stamp in (self.top / 'build/stamps').glob('*.txt'):
            stamp.write_text('{"key": 1}')
        self.assertEqual(self.build()[0], ['a.cpp', 'b.cpp', 'bank.c'])

    def test_new_pages_with_an_old_plan(self):
        """Only runtime/ was copied: the plan still compiles the upstream geometry engine."""
        engine = {'upstream/runner/vendor/melonds/GPU3D.cpp': 'OLD ', 'stage.cpp': 'NEW '}
        for name, text in engine.items():
            (self.top / name).parent.mkdir(parents=True, exist_ok=True)
            (self.top / name).write_text(text)
        (self.top / 'repo/tools').mkdir()
        (self.top / 'repo/tools/stage.py').write_text('import shutil, sys; from pathlib import Path\n'
                                                      'Path(sys.argv[2]).parent.mkdir(exist_ok=True); shutil.copy(*sys.argv[1:])\n')
        job = self.plan['compile'][1]

        def engine_from(src):
            job['argv'][-1] = job['src'] = src
            (self.top / 'plan.json').write_text(json.dumps(self.plan))
        engine_from('{upstream}/runner/vendor/melonds/GPU3D.cpp')
        self.assertEqual(self.build()[1], 'A 1 2 OLD BANK ')  # an older source with its own plan
        (self.top / 'repo/runtime/dev_wide_clip.hpp').write_text('')
        with self.assertRaisesRegex(SystemExit, 'older than the source.*tools/ and release/'):
            self.build()
        self.assertEqual(self.compiled_files(), [])  # stopped before the first file
        self.plan['stage'] = [['tools/stage.py', str(self.top / 'stage.cpp'), '{build}/dev-soft3d-source/GPU3D.cpp']]
        engine_from('{build}/dev-soft3d-source/GPU3D.cpp')
        self.assertEqual(self.build(), (['GPU3D.cpp'], 'A 1 2 NEW BANK '))

    def test_this_source_and_its_plan_belong_together(self):
        BUILD.check_wide_columns(json.loads((ROOT / 'release/build-plan-966.json').read_text(encoding='utf-8')))

    def test_windows_geometry_uses_the_renderer_headers(self):
        """Windows treats the runner's gpu3d.h as a match for GPU3D.h, even when the case differs."""
        plan = json.loads((ROOT / 'release/build-plan-966.json').read_text(encoding='utf-8'))
        jobs = [job for job in plan['compile'] if Path(job['out']).parent.name == 'dev_geometry_backend']
        self.assertIn('{repo}/runtime/dev_geometry.cpp', [job['src'] for job in jobs])

        # Reproduce the conflicting names without an upstream checkout or a case-insensitive filesystem.
        renderer = PureWindowsPath('{upstream}/runner/vendor/melonds')
        staged = PureWindowsPath('{build}/dev-soft3d-header')
        runner = PureWindowsPath('{upstream}/runner/src')
        headers = {runner / 'gpu3d.h', renderer / 'GPU3D.h', renderer / 'GPU3D_Soft.h', staged / 'GPU3D_Soft.h'}
        for job in jobs:
            folders = [PureWindowsPath(ntpath.normpath(arg[2:])) for arg in job['argv'] if arg.startswith('-I')]
            for expected in (renderer / 'GPU3D.h', staged / 'GPU3D_Soft.h'):
                with self.subTest(source=job['src'], header=expected.name):
                    candidates = (folder / expected.name for folder in folders)
                    self.assertEqual(next((path for path in candidates if path in headers), None), expected)


if __name__ == '__main__':
    unittest.main()
