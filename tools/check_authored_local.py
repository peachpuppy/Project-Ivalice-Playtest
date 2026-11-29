"""Plan finite public Python checks; execute only with --authored-run.

Trusted public source is required. This is a check runner, not a security sandbox.
Native builds and original preparation/execution are deliberately unsupported.
"""
import argparse
import ast
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import subprocess
import sys
import re
import types

sys.dont_write_bytecode = True

SUITES = (
    'test_record_clear_preparation.py',
    'test_continuation_symbolic_contract.py',
    'test_continuation_path_inventory.py',
    'test_record_clear.py',
    'test_post_exmem_static.py',
    'test_post_exmem_handoff.py',
    'test_native_record_clear.py',
    'test_local_checks.py',
)
GUARD = 'tools/reference_source_guard.py'
REQUIRED = ('AGENTS.md', 'CMakeLists.txt', 'CMakePresets.json', GUARD)
# Same public native-source families used by the existing preparation snapshot.
SUPPORT = (('runtime', ('*.c', '*.h')),
           ('tests', ('*.c', '*.h', '*.cpp', '*.inc', '*.md')),
           ('examples', ('*.c', '*.h')))
FIXTURES = 'tests/fixtures/exmem-source-bindings-v1'
TIMEOUT_SECONDS = 60
LOADED_RECIPE_SHA256 = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()


class CheckError(ValueError):
    pass


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def public_name(value):
    """Accept only repository-relative public source names, never cache paths."""
    if not isinstance(value, str) or '\\' in value or ':' in value:
        raise CheckError('public relative path required')
    path = PurePosixPath(value)
    if path.is_absolute() or not path.parts or any(p in ('.', '..') for p in path.parts):
        raise CheckError('public relative path required')
    if path.as_posix() != value:
        raise CheckError('canonical public path required')
    for part in path.parts:
        lowered = part.lower()
        if (lowered.startswith('.') or 'private' in lowered or
                lowered in ('build', 'rom', 'roms', 'bios', 'firmware', '__pycache__')):
            raise CheckError('private, hidden or generated path forbidden')
    if len(path.parts) > 1 and path.parts[0] not in ('tools', 'tests', 'runtime', 'docs', 'examples'):
        raise CheckError('unsupported public source directory')
    return value


def public_file(repo, name):
    path = repo / public_name(name)
    resolved = path.resolve(strict=True)
    try:
        resolved.relative_to(repo)
    except ValueError:
        raise CheckError('public source escapes repository')
    # Reject links, including directory links; resolved spelling must be exact.
    if resolved != path or not resolved.is_file():
        raise CheckError('ordinary public source file required')
    return resolved


def load_capture(repo):
    """Reuse the existing source-only AST closure helper, without copying it."""
    path = public_file(repo, GUARD)
    before = path.read_bytes()
    module = types.ModuleType('_ivalice_public_source_guard')
    module.__file__ = str(path)
    # Execute precisely the bytes read, never an ignored bytecode cache.
    exec(compile(before, str(path), 'exec'), module.__dict__)
    if path.read_bytes() != before:
        raise CheckError('source guard changed while loading')

    # The historical guard is left unchanged on disk. Its AST policy rejects
    # dynamic loading, so account for these two fixed, trusted loaders explicitly.
    # Only these exact statements are omitted from AST inspection; fingerprints
    # always describe the complete original bytes, never the inspection view.
    fixed = {
        'tools/check_authored_local.py': (
            "exec(compile(before, str(path), 'exec'), module.__dict__)",),
        'tests/test_record_clear.py': (
            'import importlib.util',
            "spec = importlib.util.spec_from_file_location('record_check', Path(__file__).with_name('check_record_clear.py'))",
            'checker = importlib.util.module_from_spec(spec)',
            'spec.loader.exec_module(checker)'),
    }
    def inspection_bytes(file):
        name = Path(file).relative_to(repo).as_posix()
        raw = public_file(repo, name).read_bytes()
        if name not in fixed:
            return raw
        tree = ast.parse(raw, filename=name)
        wanted = [ast.dump(ast.parse(text).body[0]) for text in fixed[name]]
        nodes = list(ast.walk(tree))
        lines = raw.splitlines(keepends=True)
        for shape in wanted:
            matches = [node for node in nodes if ast.dump(node) == shape]
            if len(matches) != 1:
                raise CheckError('fixed public loader changed: ' + name)
            node = matches[0]
            if node.lineno != node.end_lineno:
                raise CheckError('fixed public loader must occupy one physical line')
            index = node.lineno - 1
            line = lines[index]
            prefix, suffix = line[:node.col_offset], line[node.end_col_offset:].strip()
            if prefix.strip() or (suffix and not suffix.startswith(b'#')):
                raise CheckError('fixed public loader must occupy its own physical line')
            # UTF-8 AST columns are byte offsets. Reject shared/compound lines
            # before omitting a statement, so no unrelated code can be hidden.
            lines[index] = prefix + b'pass\n'
        return b''.join(lines)

    module.read_source = inspection_bytes
    def capture_checked(repo, roots):
        if path.read_bytes() != before:
            raise CheckError('loaded public source guard drift')
        pending = set(roots)
        if 'tests/test_record_clear.py' in pending:
            pending.add('tests/check_record_clear.py')
        while True:
            scan = module.capture(repo, roots=tuple(sorted(pending)))
            if (not isinstance(scan, dict) or set(scan) != {'schema', 'roots', 'sources'} or
                    type(scan['schema']) is not int or scan['schema'] != 1 or
                    scan['roots'] != sorted(pending) or not isinstance(scan['sources'], dict) or
                    not pending.issubset(scan['sources'])):
                raise CheckError('invalid adapted public source closure')
            sources = {}
            for name, sha in scan['sources'].items():
                raw = public_file(repo, name).read_bytes()
                if sha != digest(inspection_bytes(repo / name)):
                    raise CheckError('public source changed during AST inspection')
                sources[name] = digest(raw)
                # unittest discovery can import other flat test modules. Bind
                # both test/tools candidates conservatively if names collide.
                for node in ast.walk(ast.parse(raw, filename=name)):
                    if isinstance(node, ast.Import):
                        modules = [item.name for item in node.names]
                    elif isinstance(node, ast.ImportFrom):
                        modules = [node.module] if node.module else []
                    else:
                        continue
                    for imported in modules:
                        first = imported.split('.')[0]
                        local = repo / 'tests' / first
                        if local.is_dir() or ('.' in imported and local.with_suffix('.py').is_file()):
                            raise CheckError('test package import unsupported')
                        if local.with_suffix('.py').is_file():
                            pending.add('tests/' + first + '.py')
                if name == 'tests/test_record_clear.py':
                    pending.add('tests/check_record_clear.py')
            if pending.issubset(sources):
                break
        if path.read_bytes() != before:
            raise CheckError('loaded public source guard drift')
        return {'schema': 1, 'roots': list(roots), 'sources': dict(sorted(sources.items()))}
    return capture_checked


def snapshot(repo, capture, recipe=None):
    if recipe is None and digest(Path(__file__).read_bytes()) != LOADED_RECIPE_SHA256:
        raise CheckError('loaded runner recipe drift')
    recipe = Path(recipe or __file__).resolve()
    roots = tuple('tests/' + suite for suite in SUITES) + (GUARD,)
    closure = capture(repo, roots=roots)
    if (not isinstance(closure, dict) or set(closure) != {'schema', 'roots', 'sources'} or
            type(closure.get('schema')) is not int or
            closure.get('schema') != 1 or closure.get('roots') != list(roots) or
            not isinstance(closure.get('sources'), dict) or
            not set(roots).issubset(closure['sources']) or
            any(not isinstance(value, str) or not re.fullmatch('[0-9a-f]{64}', value)
                for value in closure['sources'].values())):
        raise CheckError('invalid public source closure')
    names = set(REQUIRED) | set(roots) | set(closure['sources'])
    for folder, patterns in SUPPORT:
        if not (repo / folder).is_dir():
            raise CheckError('public support directory missing')
        for pattern in patterns:
            names.update(p.relative_to(repo).as_posix() for p in (repo / folder).glob(pattern))
    fixture = repo / FIXTURES
    if not fixture.is_dir():
        raise CheckError('public source-binding fixture directory missing')
    names.update(p.relative_to(repo).as_posix() for p in fixture.rglob('*') if p.is_file())
    files = {name: digest(public_file(repo, name).read_bytes()) for name in sorted(names)}
    if any(files[name] != sha for name, sha in closure['sources'].items()):
        raise CheckError('source closure changed while capturing')
    return {'schema': 1, 'public_files': files,
            'recipe_files': {'check_authored_local.py': digest(recipe.read_bytes())},
            'suite_keyset': list(SUITES), 'timeout_seconds': TIMEOUT_SECONDS,
            'python': {'executable': sys.executable, 'version': sys.version},
            'platform': sys.platform}


def fingerprint(state):
    return digest(json.dumps(state, sort_keys=True, separators=(',', ':')).encode('utf-8'))


def select_suites(changed):
    """Exact test edits select that suite; every other code edit selects all."""
    if not changed:
        return list(SUITES), 'default complete allowlist'
    selected = set()
    for value in changed:
        name = public_name(value)
        if name.startswith('tests/') and name[6:] in SUITES:
            selected.add(name[6:])
        elif name.startswith('docs/') and PurePosixPath(name).suffix.lower() == '.md':
            continue
        else:
            # Unknown files are conservative too; do not guess a dependency.
            return list(SUITES), 'shared or unknown change: complete allowlist'
    return [suite for suite in SUITES if suite in selected], 'explicit test edits or unbound documentation'


def command(repo, suite):
    if suite not in SUITES:
        raise CheckError('suite outside authored allowlist')
    public_file(repo, 'tests/' + suite)
    return [sys.executable, '-B', '-I', '-m', 'unittest', 'discover',
            '-s', str(repo / 'tests'), '-p', suite, '-v']


def unittest_count(raw):
    """Require one consistent positive summary and a final successful verdict."""
    summaries = list(re.finditer(r'^Ran [^\r\n]*\r?$', raw, re.MULTILINE))
    if len(summaries) != 1:
        raise CheckError('one positive final unittest completion/count required')
    summary = summaries[0]
    count = re.fullmatch(r'Ran ([1-9][0-9]*) tests? in [0-9]+(?:\.[0-9]+)?s\r?',
                         summary.group())
    earlier = raw[:summary.start()]
    if (not count or
            re.search(r'^(?:OK(?:[ \t].*)?|FAILED\b[^\r\n]*)\r?$', earlier, re.MULTILINE) or
            not re.fullmatch(r'\s*OK(?: \([^\r\n]*\))?\s*', raw[summary.end():])):
        raise CheckError('positive final unittest completion/count missing or contradictory')
    return int(count.group(1))


def run_checks(repo, authored_run=False, out=None, changed=(), capture=None,
               execute=None, recipe=None):
    repo = Path(repo).resolve(strict=True)
    # Reject accidental private/build roots before loading any repository helper.
    for part in repo.parts:
        if 'private' in part.lower() or part.lower() in ('build', '__pycache__', '.git'):
            raise CheckError('public repository root required')
    selected, reason = select_suites(changed)
    capture = capture or load_capture(repo)
    execute = execute or subprocess.run
    baseline = snapshot(repo, capture, recipe)
    if snapshot(repo, capture, recipe) != baseline:
        raise CheckError('source changed during initial capture')
    report = {'schema': 1, 'status': 'NOT_RUN', 'mode': 'authored-run' if authored_run else 'plan',
              'original_execution': False, 'native_build': 'NOT_RUN',
              'selection_reason': reason, 'selected_suites': selected,
              'fingerprint': fingerprint(baseline), 'snapshot': baseline,
              'results': [{'suite': suite, 'status': 'NOT_RUN'} for suite in SUITES]}
    if not authored_run:
        return report
    if out is None:
        raise CheckError('--out is required for an authored run')
    out = Path(out).resolve()
    if out.exists():
        raise CheckError('new attempt directory required; preserve prior evidence')
    try:
        out.relative_to(repo)
    except ValueError:
        pass
    else:
        raise CheckError('attempt logs must be outside the public source checkout')
    try:
        repo.relative_to(out)
    except ValueError:
        pass
    else:
        raise CheckError('attempt directory cannot contain the source repository')
    if any('private' in part.lower() for part in out.parts):
        raise CheckError('private output directory forbidden')
    out.mkdir(parents=True, exist_ok=False)
    environment = {key: value for key, value in os.environ.items()
                   if key.upper() not in ('PYTHONPATH', 'PYTHONHOME')}
    environment['PYTHONDONTWRITEBYTECODE'] = '1'
    report['status'] = 'PASS' if selected else 'NOT_RUN'
    for result in report['results']:
        if result['suite'] not in selected:
            continue
        try:
            if snapshot(repo, capture, recipe) != baseline:
                raise CheckError('public source keyset/content or recipe drift before check')
            argv = command(repo, result['suite'])
            log = out / (result['suite'] + '.log')
            result['log'] = log.name
            with log.open('xb') as stream:
                process = execute(argv, cwd=str(repo), env=environment, shell=False,
                                  stdin=subprocess.DEVNULL, stdout=stream,
                                  stderr=subprocess.STDOUT, timeout=TIMEOUT_SECONDS)
            exit_code = getattr(process, 'returncode', None)
            if type(exit_code) is not int:
                raise CheckError('integer child exit code required')
            result['exit_code'] = exit_code
            result['status'] = 'PASS' if exit_code == 0 else 'FAIL'
            if result['status'] == 'PASS':
                raw = log.read_text(encoding='utf-8', errors='replace')
                result['tests_run'] = unittest_count(raw)
            if snapshot(repo, capture, recipe) != baseline:
                raise CheckError('public source keyset/content or recipe drift after check')
        except subprocess.TimeoutExpired:
            result.update(status='TIMEOUT', reason='authored unittest process exceeded 60 seconds')
        except (OSError, ValueError, SyntaxError) as error:
            result.update(status='FAIL', reason=str(error))
        if result.get('log'):
            path = out / result['log']
            if path.exists():
                result['log_sha256'] = digest(path.read_bytes())
        if result['status'] != 'PASS':
            report['status'] = result['status']
            break
    # A timeout or failed child may also have changed source. Never hide that fact.
    try:
        final = snapshot(repo, capture, recipe)
        report['final_fingerprint'] = fingerprint(final)
        if final != baseline:
            report['source_drift'] = True
            if report['status'] != 'TIMEOUT':
                report['status'] = 'FAIL'
    except (OSError, ValueError, SyntaxError) as error:
        report['source_drift'] = True
        report['final_capture_error'] = str(error)
        if report['status'] != 'TIMEOUT':
            report['status'] = 'FAIL'
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    return report


def compact(report):
    return {key: report[key] for key in ('status', 'mode', 'fingerprint', 'original_execution',
                                        'native_build', 'selected_suites', 'results')}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--repo', type=Path, required=True, help='trusted public source checkout')
    parser.add_argument('--changed', action='append', default=[], metavar='PUBLIC_RELATIVE_FILE')
    parser.add_argument('--authored-run', action='store_true', help='run only fixed public Python suites')
    parser.add_argument('--out', type=Path, help='new authored-log/report directory; never a cache input')
    args = parser.parse_args(argv)
    try:
        report = run_checks(args.repo, args.authored_run, args.out, args.changed)
    except (OSError, ValueError, SyntaxError) as error:
        print(json.dumps({'status': 'FAIL', 'reason': str(error), 'original_execution': False}))
        return 1
    print(json.dumps(compact(report), sort_keys=True))
    return 0 if report['status'] in ('PASS', 'NOT_RUN') else 1


if __name__ == '__main__':
    sys.exit(main())
