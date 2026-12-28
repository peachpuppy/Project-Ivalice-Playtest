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
from pathlib import Path, PureWindowsPath
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('build_game_portable', ROOT / 'tools' / 'build_game_portable.py')
BUILD = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(BUILD)

# Copies the source with each `#include "x"` replaced by the header's text, lists what it read as
# clang does (-MF) and notes every call. As the linker it joins the objects.
COMPILER = r'''
import re, sys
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
with open(args[args.index('--calls') + 1], 'a') as log:
    log.write(src.name + '\n')
'''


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
        for name in ('repo/runtime', 'package', 'toolchain/bin', 'upstream'):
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
                                                         '--calls', str(self.top / 'calls.txt'), '-c', src]})
        self.plan = {'format': 1, 'toolchain': 'stand-in', 'target': 'game.exe', 'stage': [], 'archive': [], 'compile': jobs,
                     'link': {'rsp': [], 'argv': [sys.executable, '-B', str(self.top / 'compiler.py'), 'link'] +
                              [job['out'] for job in jobs] + ['-o', '{build}/game.exe']}}
        (self.top / 'plan.json').write_text(json.dumps(self.plan))
        old = BUILD.REPO
        BUILD.REPO = self.top / 'repo'
        self.addCleanup(setattr, BUILD, 'REPO', old)

    def build(self, package=None):
        """-> (files compiled, text of the finished program)"""
        package = package or self.top / 'package'
        calls = self.top / 'calls.txt'
        calls.write_text('')
        with contextlib.redirect_stdout(io.StringIO()):
            BUILD.main(['--package', str(package), '--upstream', str(self.top / 'upstream'), '--toolchain',
                        str(self.top / 'toolchain'), '--build', str(self.top / 'build'), '--plan', str(self.top / 'plan.json'),
                        '--jobs', '2'])
        return sorted(calls.read_text().split()), (package / 'native-build-01/game.exe').read_text()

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
        self.assertEqual((self.top / 'calls.txt').read_text(), '')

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
        self.assertEqual((self.top / 'calls.txt').read_text(), '')  # stopped before the first file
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
