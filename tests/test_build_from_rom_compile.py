"""How tools/build_from_rom.py and tools/build_private_dev_boot.py compile the ARM9 body on Linux:
as the recipe's equal parts with several compilers at once, plus the "still compiling" line.
Mocked compiler and authored text only: no ROM, no generated game code, nothing is compiled."""
import gc
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
from types import SimpleNamespace
import unittest
import weakref
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import build_from_rom as B  # noqa: E402
import build_private_dev_boot as builder  # noqa: E402
import split_cpu0_body as S  # noqa: E402
from dev_boot_build_inputs import prepared_build_inputs  # noqa: E402


class RecipeArchive(unittest.TestCase):
    def test_one_read_and_no_rewind(self):
        files = {'a.txt': b'first', 'b.txt': b'second', 'empty.txt': b''}
        archive = B.tester_recipe.deterministic_tar(files)
        manifest = {'archive': 'sample.tar.xz', 'archive_sha256': B.tester_recipe.sha256(archive),
                    'files': {name: {'kind': 'text'} for name in files},
                    'banks': []}
        # A forward-only reader catches a second pass even when the entire test archive fits in memory.
        stream = tarfile.open(fileobj=io.BytesIO(archive), mode='r|xz')
        with patch.object(Path, 'read_bytes', return_value=archive) as read, \
             patch.object(tarfile, 'open', return_value=stream):
            self.assertEqual(B.read_recipe_archive(Path('recipe'), manifest), files)
        read.assert_called_once()

    def test_bad_digest_stops_before_decompression(self):
        manifest = {'archive': 'sample.tar.xz', 'archive_sha256': B.tester_recipe.sha256(b'expected')}
        with patch.object(Path, 'read_bytes', return_value=b'changed'), patch.object(B.tester_recipe, 'read_tar') as unpack:
            with self.assertRaisesRegex(SystemExit, 'recipe archive differs from its manifest'):
                B.read_recipe_archive(Path('recipe'), manifest)
        unpack.assert_not_called()

    def test_later_member_still_requires_a_plain_file_name(self):
        archive = B.tester_recipe.deterministic_tar({'a.txt': b'first', 'folder/b.txt': b'second'})
        with self.assertRaisesRegex(ValueError, 'unexpected recipe archive member'):
            B.tester_recipe.read_tar(archive)

    def test_duplicate_name_cannot_replace_an_earlier_file(self):
        buffer = io.BytesIO()
        with tarfile.open(fileobj=buffer, mode='w:xz') as tar:
            for content in (b'first', b'second'):
                info = tarfile.TarInfo('same.txt')
                info.size = len(content)
                tar.addfile(info, io.BytesIO(content))
        with self.assertRaisesRegex(ValueError, 'duplicate recipe archive member'):
            B.tester_recipe.read_tar(buffer.getvalue())

    def test_invalid_flat_member_names(self):
        for name in ('C:sample.txt', 'sample.txt:note', 'file.', 'file ', 'line\nbreak'):
            with self.subTest(name=name), self.assertRaisesRegex(ValueError, 'unexpected recipe archive member'):
                B.tester_recipe.read_tar(B.tester_recipe.deterministic_tar({name: b''}))

    def test_archive_contains_exactly_text_and_referenced_patches(self):
        manifest = {'archive': 'sample.tar.xz',
                    'files': {'a.txt': {'kind': 'text'}, 'a.c': {'kind': 'translate'}},
                    'banks': [{'files': {'a.c': {'patch': 'a.patch.json'}}}]}

        def read(files):
            data = B.tester_recipe.deterministic_tar(files)
            with patch.object(Path, 'read_bytes', return_value=data):
                return B.read_recipe_archive(Path('recipe'), dict(manifest, archive_sha256=B.tester_recipe.sha256(data)))

        exact = {'a.txt': b'first', 'a.patch.json': b'[]'}
        self.assertEqual(read(exact), exact)
        for name in exact:
            with self.subTest(name=name), self.assertRaisesRegex(SystemExit, 'recipe archive missing member'):
                read({k: v for k, v in exact.items() if k != name})
        with self.assertRaisesRegex(SystemExit, 'unexpected recipe archive member'):
            read({**exact, 'unused.txt': b''})


class CachedTranslation(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.source = self.root / 'mirror'
        self.source.mkdir()
        self.rom = self.root / 'sample.bin'
        self.rom.write_bytes(b'input')
        self.outputs = {'unit.c': b'int run(void) { return 1; }', 'unit.h': b'int run(void);'}
        self.bank = {'bank': 'unit', 'files': dict.fromkeys(self.outputs, {}), 'config': 'options', 'bin': 'input'}
        files = {'input': {'kind': 'rom', 'offset': 0, 'length': 5, 'sha256': B.tester_recipe.sha256(b'input')},
                 'options': {'kind': 'text', 'sha256': B.tester_recipe.sha256(b'options')}}
        for name, data in self.outputs.items():
            (self.source / name).write_bytes(data)
            files[name] = {'kind': 'translate', 'bank': 'unit', 'sha256': B.tester_recipe.sha256(data)}
        self.manifest = {'pre_package': 'before', 'package': 'after', 'files': files, 'banks': [self.bank],
                         'stitch': {'counts': [], 'options': []}, 'stitched': {}}

    def prepare(self, translator=None, before_stitch=None):
        def stitch(command, **options):
            if before_stitch is not None:
                before_stitch()
            source = Path(command[command.index('--package') + 1])
            target = Path(command[command.index('--out') + 1])
            shutil.copytree(source, target)
            return SimpleNamespace(returncode=0)

        with patch.object(B.tester_recipe, 'load_manifest', return_value=self.manifest), \
             patch.object(B, 'read_recipe_archive', return_value={'options': b'options'}), \
             patch.object(B.tester_recipe, 'verify_rom', return_value=b'') as verify, patch.object(B, 'say'), \
             patch.object(B, 'translate', return_value=self.outputs, side_effect=translator) as translate, \
             patch.object(B, 'run_in_background', side_effect=stitch):
            _, final = B.regenerate(self.root, self.rom, self.root, Path('translator'), self.root / 'out',
                                    1, cached_source=self.source)
        self.assertEqual(verify.call_count, 2)
        for name, data in self.outputs.items():
            self.assertEqual((final / name).read_bytes(), data)
        return translate.call_count

    def test_translation_buffers_are_released_before_stitching(self):
        class Buffer(bytearray):
            pass

        references = []

        def translate(*args):
            outputs = {name: Buffer(data) for name, data in self.outputs.items()}
            references.extend(weakref.ref(data) for data in outputs.values())
            return outputs

        def check_buffers():
            gc.collect()
            self.assertEqual(len(references), len(self.outputs))
            self.assertTrue(all(reference() is None for reference in references))

        (self.source / 'unit.h').write_bytes(b'stale')
        self.assertEqual(self.prepare(translate, check_buffers), 1)

    def test_bad_translator_output_stops_before_stitching(self):
        (self.source / 'unit.h').write_bytes(b'stale')
        with self.assertRaisesRegex(SystemExit, 'MISMATCH unit.h'):
            self.prepare(lambda *args: {**self.outputs, 'unit.h': b'wrong'},
                         lambda: self.fail('stitching started with an unchecked bank'))

    def test_exact_translation_needs_no_translator_and_uses_independent_files(self):
        self.assertEqual(self.prepare(), 0)
        (self.source / 'unit.c').write_bytes(b'changed')
        before = self.root / 'out/DevBoot/before/unit.c'
        self.assertEqual(before.read_bytes(), self.outputs['unit.c'])

    def test_same_size_stale_header_retranslates_the_bank(self):
        (self.source / 'unit.h').write_bytes(b'int old(void);')
        self.assertEqual(self.prepare(), 1)

    def test_missing_header_retranslates_the_bank(self):
        (self.source / 'unit.h').unlink()
        self.assertEqual(self.prepare(), 1)

    def test_link_to_identical_bytes_retranslates_the_bank(self):
        header = self.source / 'unit.h'
        header.rename(self.root / 'other')
        try:
            header.symlink_to(self.root / 'other')
        except OSError:
            self.skipTest('links unavailable')
        self.assertEqual(self.prepare(), 1)

    def test_changed_input_still_stops_before_reusing_a_translation(self):
        self.rom.write_bytes(b'other')
        with self.assertRaisesRegex(SystemExit, 'MISMATCH input'):
            self.prepare()


class CompileCommand(unittest.TestCase):
    def command(self, linux, jobs, parts, banks=()):
        seen = []
        with patch.object(B, 'run_with_heartbeat', side_effect=lambda command, *a, **k: seen.append(command) or 0), \
             patch.object(B, 'say'):
            B.compile_package(Path('devboot'), Path('final'), Path('ndsrecomp'), jobs, parts, linux=linux,
                              split_banks=banks)
        return seen[0]

    def test_failed_cmake_only_names_the_log_that_exists(self):
        for linux in (True, False):
            with self.subTest(linux=linux), tempfile.TemporaryDirectory() as temporary, \
                 patch.object(B, 'run_with_heartbeat', return_value=1), patch.object(B, 'say'):
                final = Path(temporary) / 'café & setup' / 'startup-synthetic'
                output = final / 'native-build-01'
                output.mkdir(parents=True)
                for name in (None, 'configure.log', 'build.log'):
                    if name:
                        (output / name).write_text('private diagnostic')
                    with self.subTest(log=name):
                        with self.assertRaises(SystemExit) as stopped:
                            B.compile_package(final.parent, final, Path('source'), linux=linux)
                        expected = ('See native-build-01/' + name if name else
                                    'Check the earlier Setup output for the cause.')
                        self.assertEqual(str(stopped.exception), 'compile failed. ' + expected)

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
        self.assertIn('--light-rows', command)

    def test_linux_without_a_split_recipe_keeps_the_one_file(self):
        command = self.command(True, 4, 0)
        self.assertNotIn('--cpu0-parts', command)
        self.assertEqual(command[command.index('--jobs') + 1], '4')

    def test_windows_developer_route_is_unchanged(self):
        command = self.command(False, 16, 16, ['copy_cpu0_244=9'])
        self.assertFalse([x for x in command if x.startswith(('--generated-opt', '--light-rows'))])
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
        changes = ('setup cache: removed', 'setup cache: starting from scratch')
        self.assertEqual([line for line in self.said if line.startswith(changes)], [])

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
        self.assertFalse([line for line in self.said if 'starting from scratch' in line])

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
    def test_sudo_is_refused_before_anything_is_written(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            shutil.copy(ROOT / 'tools/launcher/linux/setup.sh', root / 'setup.sh')
            (root / 'bin').mkdir()
            fake = root / 'bin' / 'id'
            fake.write_text('#!/bin/sh\necho 0\n')
            fake.chmod(0o755)
            before = tree(root)
            path = str(root / 'bin') + os.pathsep + os.environ['PATH']

            def run(sudo_uid):
                return subprocess.run(['bash', str(root / 'setup.sh'), '--check'], capture_output=True, text=True,
                                      env=dict(os.environ, PATH=path, SUDO_UID=sudo_uid))
            refused = run('1000')
            self.assertEqual(refused.returncode, 7)
            self.assertIn('Please run ./setup.sh without sudo. Nothing was changed.', refused.stdout)
            self.assertNotIn('without sudo', run('0').stdout)  # a computer that is only used as root
            self.assertEqual(tree(root), before)

    def test_full_compiler_counter_does_not_announce_linking(self):
        script = (ROOT / 'tools/launcher/linux/setup.sh').read_text()
        start = script.index('while kill -0 "$BUILDER"')
        loop = script[start:script.index('\ndone\n', start) + 6]
        harness = """
BUILDER=1
BUILD=build
LOG=setup.log
build_log=build/DevBoot/startup-1/native-build-01/build.log
STARTED=0
LAST=0
SHOWN=''
elapsed=0
date() { echo "$elapsed"; }
say() { echo "$*"; }
cache_line() { :; }
kill() { (( elapsed <= 140 )); }
wait_for_progress() {
    elapsed=$((elapsed + 20))
    if (( elapsed == 60 )); then
        echo '[100%] Building CXX object another.o' >> "$build_log"
    elif (( elapsed == 120 )); then
        echo '[100%] Linking CXX executable ivalice_dev_boot' >> "$build_log"
    elif (( elapsed == 140 )); then
        echo '12:02:20 built /tmp/still compiling/ivalice_dev_boot' >> "$LOG"
    fi
}
"""
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            folder = root / 'build' / 'DevBoot' / 'startup-1' / 'native-build-01'
            folder.mkdir(parents=True)
            (folder / 'build.log').write_text('[ 95%] Building C object large.o\n')
            (root / 'setup.log').write_text('12:00:00 compiling (this takes a while)\n')
            result = subprocess.run(['bash', '-c', harness + loop], cwd=root,
                                    capture_output=True, text=True, check=True)
            self.assertEqual(result.stdout.splitlines(), [
                '  0 min: Compiling the game. Some files take several minutes.',
                '  1 min: Still working. Please keep this window open.',
                '  2 min: Linking the game.',
                '  2 min: Finishing setup.',
            ])

    def test_progress_wait_checks_for_completion_between_updates(self):
        script = (ROOT / 'tools/launcher/linux/setup.sh').read_text()
        start = script.index('wait_for_progress() {')
        function = script[start:script.index('\n}\n', start) + 3]
        harness = """
BUILDER=123
elapsed=0
kill() { [[ $1 == -0 && $2 == "$BUILDER" && $elapsed -lt $limit ]]; }
sleep() { elapsed=$((elapsed + $1)); }
limit=$1
wait_for_progress
echo "$elapsed"
"""
        for runtime in (0, 1, 7, 20, 35):
            result = subprocess.run(['bash', '-eu', '-c', function + harness, 'test', str(runtime)],
                                    check=True, capture_output=True, text=True)
            self.assertEqual(int(result.stdout), min(runtime, 20))

    def reason(self, log, compile='', ours=True, cache=True, code=1, work=(), configure=None):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            label = root / 'build' / 'DevBoot' / 'startup-1' / 'native-build-01'
            label.mkdir(parents=True)
            if configure is not None:
                (label / 'configure.log').write_text(configure)
            if compile is not None:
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

    def test_missing_source_stops_at_configuration(self):
        config = 'CMake Error at /private/path/CMakeLists.txt:68:\n  Cannot find source file:\n  tests/example.cpp\n'
        text = self.reason('compile failed. See native-build-01/configure.log\n', compile=None, configure=config)
        self.assertIn('configure.log', text)
        self.assertIn('complete package', text)
        for private in ('build.log', '/private/path', 'ROOT/cache'):
            self.assertNotIn(private, text)
        full = self.reason('No space left on device\n', compile=None, configure=config)
        self.assertIn('the disk is full', full)
        self.assertNotIn('configure.log', full)

    def test_configuration_diagnostic_does_not_depend_on_cmake_wording(self):
        text = self.reason('failed', compile=None, configure='Fehler: /private/path')
        self.assertIn('configure.log', text)
        self.assertNotIn('/private/path', text)
        self.assertNotIn('ROOT/cache', text)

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
            self.assertIn('10 GB', text)

    def test_busy_cache_is_not_offered_for_deletion(self):
        text = self.reason('another setup is using /cache. Wait until it is done and run Setup again\n')
        self.assertIn('Leave the cache in place', text)
        self.assertNotIn('delete', text.lower())

    def test_space_warning_is_advisory(self):
        script = (ROOT / 'tools/launcher/linux/setup.sh').read_text()
        start = script.index('warn_if_low_space() {')
        function = script[start:script.index('\n}\n', start) + 3]
        harness = """
say() { echo "$*"; }
free=$1
df() {
    [[ "$free" != unavailable ]] || return 1
    echo 'Filesystem 1024-blocks Used Available Capacity Mounted on'
    echo "test 20000000 10 $free 1% /folder with spaces"
}
warn_if_low_space '/folder with spaces'
echo continued
"""
        for available in ('0', '9765624', '9765625', '20000000', 'unavailable', 'unknown'):
            result = subprocess.run(['bash', '-euo', 'pipefail', '-c', function + harness, 'test', available],
                                    check=True, text=True, capture_output=True)
            self.assertEqual('Space warning:' in result.stdout, available in ('0', '9765624'))
            self.assertTrue(result.stdout.endswith('continued\n'))

    def test_cache_space_warning_only_on_another_drive(self):
        script = (ROOT / 'tools/launcher/linux/setup.sh').read_text()
        start = script.index('warn_if_low_space() {')
        function = script[start:script.index('\n}\n', start) + 3]
        selection = script[script.index('CACHE="${XDG_CACHE_HOME'):script.index('CACHEVOL=')]
        harness = """
say() { echo "$*"; }
device=$1
free=$2
IVALICE_SETUP_CACHE=$3
ROOT='/install here'
GAME="$ROOT/game"
XDG_CACHE_HOME='/cache here'
ARGS=()
grep() { return 0; }
mkdir() { [[ "$device" != unwritable ]]; }
stat() {
    [[ "$device" != unavailable ]] || return 1
    case "$4" in
        '/install here') echo 12 ;;
        '/cache here/project-ivalice/setup') echo "$device" ;;
        *) return 1 ;;
    esac
}
df() {
    [[ "$3" == '/cache here/project-ivalice/setup' && "$free" != unavailable ]] || return 1
    echo 'Filesystem 1024-blocks Used Available Capacity Mounted on'
    echo "cache 20000000 10 $free 1% /cache here"
}
"""
        command = function + harness + selection + 'echo continued "${#ARGS[@]}"'
        for device, free, mode, warning in [
            ('12', '0', 'on', False), ('13', '3906249', 'on', True), ('13', '3906250', 'on', False),
            ('unavailable', '0', 'on', False), ('13', 'unavailable', 'on', False), ('13', 'unknown', 'on', False),
            ('13', '0', 'off', False), ('unwritable', '0', 'on', False),
        ]:
            with self.subTest(device=device, free=free, mode=mode):
                result = subprocess.run(['bash', '-euo', 'pipefail', '-c', command, 'test', device, free, mode],
                                        check=True, text=True, capture_output=True)
                self.assertEqual('Space warning:' in result.stdout, warning)
                self.assertEqual('IVALICE_SETUP_CACHE=off' in result.stdout, warning)
                arguments = 0 if mode == 'off' or device == 'unwritable' else 2
                self.assertTrue(result.stdout.endswith(f'continued {arguments}\n'))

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
    def test_upgrade_only_adopts_recognized_default_settings(self):
        old = 'compiler version\n'
        current = old + B.DEFAULT_SETTINGS
        with tempfile.TemporaryDirectory() as tmp, patch.object(B.shutil, 'which', side_effect=lambda name: '/usr/bin/' + name):
            work = Path(tmp)
            cache = work / 'build/CMakeCache.txt'
            cache.parent.mkdir()
            self.assertFalse(B.compiler_matches(old, current, work))
            defaults = ('CMAKE_C_COMPILER:FILEPATH=/usr/bin/cc\n'
                        'CMAKE_CXX_COMPILER:FILEPATH=/usr/bin/c++\n'
                        'CMAKE_C_FLAGS:STRING=\nCMAKE_CXX_FLAGS:STRING=\n'
                        'CMAKE_EXE_LINKER_FLAGS:STRING=\nCMAKE_GENERATOR:INTERNAL=Unix Makefiles\n')
            cache.write_text(defaults)
            self.assertTrue(B.compiler_matches(old, current, work))
            self.assertFalse(B.compiler_matches(old, 'different\n' + B.DEFAULT_SETTINGS, work))
            for change in ('CMAKE_C_FLAGS:STRING=-DVALUE=1', 'CMAKE_CXX_COMPILER:FILEPATH=/custom/c++',
                           'CMAKE_TOOLCHAIN_FILE:FILEPATH=/custom/toolchain.cmake'):
                cache.write_text(defaults + change + '\n')
                self.assertFalse(B.compiler_matches(old, current, work))

    @patch.dict(os.environ, {}, clear=True)
    def test_only_build_settings_invalidate_the_default_cache(self):
        self.assertIsNone(B.build_settings_identity())
        os.environ['IVALICE_JOBS'] = '4'
        self.assertIsNone(B.build_settings_identity())
        for key in ('CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'LDFLAGS', 'CMAKE_TOOLCHAIN_FILE',
                    'CMAKE_GENERATOR', 'CMAKE_GENERATOR_PLATFORM', 'CMAKE_GENERATOR_TOOLSET'):
            with self.subTest(key=key), patch.dict(os.environ, {key: 'private-setting-one'}):
                stamp = B.build_settings_identity()
                self.assertRegex(stamp, r'^[0-9a-f]{64}$')
                os.environ[key] = 'private-setting-two'
                self.assertNotEqual(B.build_settings_identity(), stamp)

    def test_explicit_compiler_changed_in_place(self):
        with tempfile.TemporaryDirectory() as tmp:
            driver = Path(tmp) / 'custom cc'
            driver.write_bytes(b'first')
            with patch.dict(os.environ, {'CC': '"' + str(driver) + '" -m64'}, clear=True):
                stamp = B.build_settings_identity()
                driver.write_bytes(b'second')
                self.assertNotEqual(B.build_settings_identity(), stamp)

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


@unittest.skipUnless(sys.platform.startswith('linux'), 'Linux setup cache lock')
class InterruptedSetup(unittest.TestCase):
    # Use a real wrapper process and a stand-in build that never invokes a compiler.
    wrapper = """
import sys
from pathlib import Path
sys.path.insert(0, sys.argv[1])
import build_from_rom as setup
setup.compiler_identity = lambda: 'test'
cache = Path('cache')
with setup.open_cache(cache) as lock:
    setup.compile_package(Path('.'), Path('.'), Path('.'), repo=Path('.'),
                          workspace=cache / 'work', cache_lock=lock)
"""
    builder = """
import signal
import subprocess
import sys
import time
from pathlib import Path
def stop(signum, frame):
    Path('stopped').touch()
    raise SystemExit(0)
signal.signal(signal.SIGTERM, stop)
work = Path('cache/work')
work.mkdir()
(work / 'BUILD_IN_PROGRESS').touch()
if Path('compiler.py').exists():
    subprocess.Popen([sys.executable, 'compiler.py'], close_fds=True)
    while not Path('compiler-ready').exists():
        time.sleep(0.01)
    if Path('kill-builder').exists():
        import os
        os.kill(os.getpid(), signal.SIGKILL)
    if Path('crash').exists():
        import os
        os._exit(23)
(work / 'active').touch()
for _ in range(500):
    if Path('release').exists():
        break
    time.sleep(0.02)
Path('done').touch()
"""
    compiler = """
from pathlib import Path
import signal
import time
def stop(signum, frame):
    time.sleep(0.3)
    Path('compiler-finished').touch()
    raise SystemExit(0)
signal.signal(signal.SIGTERM, stop)
Path('compiler-ready').touch()
time.sleep(8)
"""

    stubborn_compiler = """
import fcntl
from pathlib import Path
import signal
import time

signal.signal(signal.SIGTERM, signal.SIG_IGN)
with Path('compiler.lock').open('w') as lock:
    fcntl.flock(lock, fcntl.LOCK_EX)
    Path('compiler-ready').touch()
    deadline = time.monotonic() + 12
    while Path('kill-builder').exists() and time.monotonic() < deadline:
        if Path('release').exists():
            break
        time.sleep(0.02)
    else:
        if Path('kill-builder').exists():
            Path('compiler-exited-normally').touch()
"""

    def wait_for(self, path):
        deadline = time.monotonic() + 5
        while not path.exists():
            if time.monotonic() > deadline:
                self.fail('timed out waiting for ' + path.name)
            time.sleep(0.02)

    @patch.object(B, 'compiler_identity', return_value='test')
    def test_lost_wrapper_does_not_expose_a_live_workspace(self, identity):
        self.interrupt_build(force=True)

    @patch.object(B, 'compiler_identity', return_value='test')
    def test_launcher_stop_reaches_the_builder(self, identity):
        self.interrupt_build(force=False)

    def test_failed_builder_does_not_leave_a_compiler_writing(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'tools').mkdir()
            (root / 'compiler.py').write_text(self.compiler)
            (root / 'tools/build_private_dev_boot.py').write_text(self.builder)
            (root / 'crash').touch()
            result = subprocess.run([sys.executable, '-B', '-c', self.wrapper, str(ROOT / 'tools')],
                                    cwd=root, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                                    text=True, timeout=15)
            self.assertIn('compile failed', result.stderr)
            self.assertTrue((root / 'compiler-finished').exists())

    def test_killed_builder_stops_compiler_that_ignores_termination(self):
        import fcntl

        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'tools').mkdir()
            (root / 'tools/build_private_dev_boot.py').write_text(self.builder)
            (root / 'compiler.py').write_text(self.stubborn_compiler)
            (root / 'kill-builder').touch()
            command = [sys.executable, '-B', '-c', self.wrapper, str(ROOT / 'tools')]
            try:
                # A pipe inherited by the compiler could hide its survival by delaying run() until it exits.
                with (root / 'errors').open('w') as errors:
                    result = subprocess.run(command, cwd=root, stdout=subprocess.DEVNULL, stderr=errors, timeout=8)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('compile failed', (root / 'errors').read_text())
                self.assertTrue((root / 'compiler-ready').exists())
                # SIGKILL delivery is asynchronous. The kernel drops the lock even if the child is a zombie.
                with (root / 'compiler.lock').open() as lock:
                    deadline = time.monotonic() + 1
                    while True:
                        try:
                            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                            break
                        except BlockingIOError:
                            if time.monotonic() >= deadline:
                                self.fail('compiler still running after its builder was killed')
                            time.sleep(0.02)
                self.assertFalse((root / 'compiler-exited-normally').exists())
            finally:
                (root / 'release').touch()

    def interrupt_build(self, force):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            cache = root / 'cache'
            (root / 'tools').mkdir()
            if not force:
                (root / 'compiler.py').write_text(self.compiler)
            (root / 'tools/build_private_dev_boot.py').write_text(self.builder)
            command = [sys.executable, '-B', '-c', self.wrapper, str(ROOT / 'tools')]
            with subprocess.Popen(command, cwd=root, stdout=subprocess.DEVNULL) as wrapper:
                started = False
                try:
                    self.wait_for(cache / 'work/active')
                    started = True
                    if force:
                        wrapper.kill()
                    else:
                        wrapper.terminate()
                    wrapper.wait(timeout=5)
                    if force:
                        with self.assertRaisesRegex(SystemExit, 'another setup'):
                            B.open_cache(cache).close()
                    else:
                        self.assertTrue((root / 'stopped').exists())
                        self.assertTrue((root / 'compiler-finished').exists())
                    self.assertTrue((cache / 'work/active').exists())
                finally:
                    (root / 'release').touch()
                    if wrapper.poll() is None:
                        wrapper.kill()
                    if started and not (root / 'stopped').exists():
                        self.wait_for(root / 'done')
            # The process may still be exiting after it wrote its final marker.
            deadline = time.monotonic() + 5
            while True:
                try:
                    B.open_cache(cache).close()
                    break
                except SystemExit as error:
                    if 'another setup' not in str(error) or time.monotonic() >= deadline:
                        raise
                    time.sleep(0.02)
            self.assertFalse((cache / 'work').exists())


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
    def build(self, extra, parts_present=True, bank_parts=0, fail_at=None):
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
                if fail_at and Path(kwargs['stdout'].name).name == fail_at:
                    return SimpleNamespace(returncode=3)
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
                if fail_at:
                    self.assertEqual(builder.main(), 3)
                    self.assertTrue((package / 'native-build-01' / fail_at).is_file())
                    return
                self.assertEqual(builder.main(), 0)
            record = json.loads((package / 'native-build-01' / 'build.json').read_text())
            return commands[-2], commands[-1], record

    def test_builder_names_the_failed_stage_log(self):
        for name in ('configure.log', 'build.log'):
            with self.subTest(stage=name), patch('sys.stdout', io.StringIO()) as output:
                self.build([], fail_at=name)
                self.assertIn('See ' + name + ' in the build folder.', output.getvalue())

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

    def test_light_rows_reach_cmake(self):
        for extra, wanted in ([], 'OFF'), (['--light-rows'], 'ON'):
            configure, _, record = self.build(extra)
            self.assertIn('-DIVALICE_DEV_BOOT_LIGHT_ROWS=' + wanted, configure)
            self.assertEqual('light_rows' in record, bool(extra))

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
