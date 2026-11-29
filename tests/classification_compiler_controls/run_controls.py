"""Authored Python-only controls with guarded imports/file access and source binding."""
import argparse
import ast
import hashlib
import importlib.abc
import importlib.util
import io
import json
import os
from pathlib import Path
import stat
import sys
import sysconfig
import unittest
from unittest import mock  # Preload before guarded production imports.
import uuid

STAGE = Path(os.path.abspath(__file__)).parent
PUBLIC = STAGE.parents[1]
TOOLS = PUBLIC / 'tools'
PUBLIC_NAMES = ('prepare_native_result_classification', 'prepare_native_caller_exchange',
                'prepare_native_record_clear', 'prepare_record_clear_run')
before = {}
captured = {}
accesses = {'public_reads': [], 'fixture_reads': [], 'fixture_writes': [], 'denied': []}
OUTPUT = PUBLIC / 'build/result-classification-package-01/compiler-controls'
attempt = OUTPUT / ('attempt-' + uuid.uuid4().hex)
fixture_root = attempt / 'fixtures'
stdlib = Path(sysconfig.get_path('stdlib')).resolve()
denied = []
bootstrapping = False

def public_source(path):
    relative = path.relative_to(PUBLIC) if inside(path, PUBLIC) else None
    if relative is None:
        return False
    # Apply excluded-name policy BEFORE any extension/directory acceptance.
    # Pure lexical check: never probe/open excluded paths to classify them.
    excluded_directories = {'bios', 'roms', 'private', 'extracted', 'extraction',
                            'assets_extracted', 'generated', 'recompiled_banks',
                            'build', 'out', 'dist', 'cmakefiles', '.vscode', '.idea',
                            '__pycache__', 'screenshots', 'recordings'}
    excluded_names = {'cmakecache.txt', 'cmakeuserpresets.json', '.ds_store', 'thumbs.db'}
    for part in relative.parts:
        folded = part.casefold()
        if (folded == '.env' or folded.startswith('.env.') or
                folded in excluded_directories or folded in excluded_names):
            return False
    if relative.as_posix() in ('.gitignore', '.gitattributes', 'CMakeLists.txt', 'CMakePresets.json'):
        return True
    if path.parent == TOOLS and path.suffix == '.py':
        return True
    if path.parent == PUBLIC/'runtime' and path.suffix in ('.c', '.h'):
        return True
    if path.parent == PUBLIC/'tests' and path.suffix in ('.py', '.c', '.h', '.cpp', '.inc', '.md'):
        return True
    return inside(path, PUBLIC/'tests/fixtures/exmem-source-bindings-v1') and path.suffix in (
        '.py', '.c', '.h', '.inc', '.json', '.md', '.txt')

def inside(path, root):
    try:
        path.relative_to(root)
        return True
    except ValueError:
        return False

def checked_ancestors(path, directory=False, required=False):
    """Inspect intended ancestry only; refuse reparse points before resolving.

    Callers first restrict the lexical namespace. Missing tails are permitted;
    existing ancestors must be directories. No directory discovery or contents.
    """
    path = Path(os.path.abspath(path))
    chain = list(reversed(path.parents)) + [path]
    for index, current in enumerate(chain):
        try:
            info = current.lstat()
        except FileNotFoundError:
            if required:
                raise ValueError('owned workspace must already exist')
            break
        if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & 0x400:
            raise ValueError('symlink/junction/reparse ancestry refused')
        if (index < len(chain)-1 or directory) and not stat.S_ISDIR(info.st_mode):
            raise ValueError('output ancestor must be a directory')
    if path.resolve() != path:
        raise ValueError('resolved output identity differs')
    return path


def validate_output_owner(workspace, output, attempt_path):
    workspace, output, attempt_path = map(Path, (workspace, output, attempt_path))
    expected = workspace / 'build/result-classification-package-01/compiler-controls'
    if any(p != Path(os.path.abspath(p)) for p in (workspace, output, attempt_path)) or \
            not workspace.is_absolute() or output != expected or attempt_path.parent != output or \
            not attempt_path.name.startswith('attempt-') or len(attempt_path.name) != 40 or \
            any(c not in '0123456789abcdef' for c in attempt_path.name[8:]):
        raise ValueError('exact owned output/attempt namespace required')
    checked_ancestors(workspace, directory=True, required=True)
    checked_ancestors(output, directory=True)
    checked_ancestors(attempt_path, directory=True)
    return output, attempt_path


def create_owned_output(workspace, output, attempt_path):
    output, attempt_path = validate_output_owner(workspace, output, attempt_path)
    output.mkdir(parents=True, exist_ok=True)
    attempt_path.mkdir()  # Exclusive: never resume/overwrite an old attempt.
    (attempt_path / 'fixtures').mkdir()


def owned_write_path(value, directory=False):
    path = Path(os.path.abspath(os.fsdecode(value)))
    bootstrap_paths = {PUBLIC/'build', PUBLIC/'build/result-classification-package-01', OUTPUT}
    if not inside(path, attempt) and not (directory and bootstrapping and path in bootstrap_paths):
        raise ValueError('write outside explicitly owned output namespace')
    return checked_ancestors(path, directory=directory)


def fail_access(event, value):
    message = '%s: %s' % (event, value)
    accesses['denied'].append(message)
    raise AssertionError('unexpected file/process access: ' + message)

def audit(event, args):
    if event.startswith(('subprocess.', 'socket.')) or event in (
            'os.system', 'os.startfile', 'os.startfile/2', 'os.fork', 'os.exec',
            'os.forkpty', 'os.posix_spawn', 'os.spawn', 'ctypes.dlopen'):
        fail_access(event, args[0] if args else '')
    if event in ('os.mkdir', 'os.remove', 'os.rmdir', 'os.rename', 'os.link', 'os.symlink'):
        for item in args[:2] if event in ('os.rename', 'os.link', 'os.symlink') else args[:1]:
            try:
                owned_write_path(item, directory=event == 'os.mkdir')
            except (ValueError, OSError):
                fail_access(event, item)
    if event in ('os.listdir', 'os.scandir'):
        directory = Path(os.fsdecode(args[0])).resolve()
        # Importlib may list the script or standard-library directory. No
        # production repository/build/toolchain discovery is permitted.
        if directory != STAGE and not inside(directory, attempt) and not (
                inside(directory, stdlib) and 'site-packages' not in directory.parts) and directory not in (
                PUBLIC/'runtime', PUBLIC/'tests') and not inside(
                directory, PUBLIC/'tests/fixtures/exmem-source-bindings-v1'):
            fail_access(event, directory)
    if event != 'open':
        return
    name, mode, flags = args
    if not isinstance(name, (str, bytes, os.PathLike)):
        fail_access(event, 'file descriptor')
    writing = bool(flags & (os.O_WRONLY | os.O_RDWR | os.O_CREAT | os.O_TRUNC | os.O_APPEND))
    if writing:
        try:
            path = owned_write_path(name)
        except (ValueError, OSError):
            fail_access(event, name)
        accesses['fixture_writes'].append(str(path))
        return
    path = Path(os.fsdecode(name)).resolve()
    if public_source(path):
        accesses['public_reads'].append(str(path))
        return
    if inside(path, attempt):
        accesses['fixture_reads'].append(str(path))
        return
    if path.parent == STAGE and path.name in ('test_controls.py', 'run_controls.py', 'CONTRACT.txt'):
        return
    if inside(path, stdlib) and 'site-packages' not in path.parts:
        # Standard-library code only, never arbitrary data/toolchain inputs.
        if path.suffix in ('.py', '.pyc', '.pyd'):
            return
    fail_access(event, path)

def sha(raw):
    return hashlib.sha256(raw).hexdigest()

original_read_bytes = Path.read_bytes

def captured_read_bytes(path):
    raw = original_read_bytes(path)
    resolved = path.resolve()
    if public_source(resolved):
        key = str(resolved)
        digest = sha(raw)
        if key in before and before[key] != digest:
            raise AssertionError('public source changed during import/control execution: ' + key)
        before[key] = digest
    return raw

class PublicLoader(importlib.abc.Loader):
    def __init__(self, path):
        self.path = path

    def create_module(self, spec):
        return None

    def exec_module(self, module):
        raw = self.path.read_bytes()
        if str(self.path) in before and before[str(self.path)] != sha(raw):
            raise AssertionError('public source changed between inspection and import')
        before[str(self.path)] = sha(raw)
        captured[str(self.path)] = raw
        module.__file__ = str(self.path)
        # Hash and compile exactly the same bytes; never consult/write public pyc.
        exec(compile(raw, str(self.path), 'exec'), module.__dict__)

class PublicFinder(importlib.abc.MetaPathFinder):
    def find_spec(self, fullname, path=None, target=None):
        if '.' in fullname:
            return None
        candidate = TOOLS / (fullname + '.py')
        if candidate.is_file():
            return importlib.util.spec_from_loader(fullname, PublicLoader(candidate), origin=str(candidate))
        return None

def write_record(name, record):
    (attempt / name).write_text(json.dumps(record, indent=2, sort_keys=True) + '\n', encoding='utf-8')

def main():
    global bootstrapping
    sys.dont_write_bytecode = True
    try:
        validate_output_owner(PUBLIC, OUTPUT, attempt)
    except (ValueError, OSError) as error:
        print('OUTPUT_PREFLIGHT_REJECTED: ' + str(error))
        return 1  # No directory or receipt is created on a rejected preflight.
    sys.addaudithook(audit)
    bootstrapping = True
    try:
        create_owned_output(PUBLIC, OUTPUT, attempt)
    except (ValueError, OSError) as error:
        print('OUTPUT_CREATION_REFUSED: ' + str(error))
        return 1
    finally:
        bootstrapping = False
    Path.read_bytes = captured_read_bytes
    finder = PublicFinder()
    sys.meta_path.insert(0, finder)
    status = 1
    outcome = {'original_execution': False, 'native_build': False,
               'compiled_original_identity_proved': False}
    try:
        # Capture inspected production roots even if an import chain changes.
        for name in PUBLIC_NAMES:
            path = TOOLS / (name + '.py')
            raw = path.read_bytes()
            before[str(path)] = sha(raw)
        policy = PUBLIC / '.gitignore'
        before[str(policy)] = sha(policy.read_bytes())
        test_path = STAGE / 'test_controls.py'
        stage_before = {name: sha((STAGE/name).read_bytes())
                        for name in ('run_controls.py', 'test_controls.py', 'CONTRACT.txt')}
        namespace = {'__name__': 'staged_compiler_controls', '__file__': str(test_path),
                     'FIXTURE_ROOT': fixture_root, 'PUBLIC_ROOT': PUBLIC,
                     'PUBLIC_SOURCE_POLICY': public_source,
                     'OUTPUT_OWNER_POLICY': validate_output_owner,
                     'CREATE_OWNED_OUTPUT': create_owned_output}
        raw = test_path.read_bytes()
        if sha(raw) != stage_before['test_controls.py']:
            raise AssertionError('test source drift before compile')
        exec(compile(raw, str(test_path), 'exec'), namespace)
        write_record('public-hashes-before.json', before)
        suite = unittest.defaultTestLoader.loadTestsFromTestCase(namespace['CompilerControls'])
        transcript = io.StringIO()
        result = unittest.TextTestRunner(stream=transcript, verbosity=2).run(suite)
        (attempt/'tests.txt').write_text(transcript.getvalue(), encoding='utf-8')
        after = {path: sha(original_read_bytes(Path(path))) for path in before}
        stage_after = {name: sha((STAGE/name).read_bytes()) for name in stage_before}
        write_record('public-hashes-after.json', after)
        write_record('stage-hashes.json', {'before': stage_before, 'after': stage_after})
        drift = sorted(path for path in before if before[path] != after[path])
        drift += [name for name in stage_before if stage_before[name] != stage_after[name]]
        outcome.update({'tests_run': result.testsRun, 'failures': len(result.failures),
                        'errors': len(result.errors), 'scenarios': namespace['case_count'](),
                        'public_source_count': len(before), 'source_drift': drift})
        status = 0 if result.wasSuccessful() and not drift and not accesses['denied'] else 1
        print(transcript.getvalue(), end='')
    except Exception as error:
        outcome['blocked'] = '%s: %s' % (type(error).__name__, error)
        print(outcome['blocked'])
        # Preserve bindings even if a production import violated the boundary.
        write_record('public-hashes-before.json', before)
    finally:
        outcome['passed'] = status == 0
        write_record('result.json', outcome)
        write_record('accesses.json', accesses)
        print(json.dumps({'attempt': str(attempt), **outcome}, sort_keys=True))
    return status

if __name__ == '__main__':
    raise SystemExit(main())
