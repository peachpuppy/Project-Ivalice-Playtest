"""The portable build keeps an object file only when its command, source and headers are unchanged.
Authored files and a stand-in compiler; no game data and no real toolchain."""
import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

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
    Path(args[args.index('-MF') + 1]).write_text('obj: ' + ' \\\n  '.join(map(name, read)) + '\n')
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

    def build(self):
        """-> (files compiled, text of the finished program)"""
        calls = self.top / 'calls.txt'
        calls.write_text('')
        with contextlib.redirect_stdout(io.StringIO()):
            BUILD.main(['--package', str(self.top / 'package'), '--upstream', str(self.top / 'upstream'), '--toolchain',
                        str(self.top / 'toolchain'), '--build', str(self.top / 'build'), '--plan', str(self.top / 'plan.json'),
                        '--jobs', '2'])
        return sorted(calls.read_text().split()), (self.top / 'package/native-build-01/game.exe').read_text()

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


if __name__ == '__main__':
    unittest.main()
