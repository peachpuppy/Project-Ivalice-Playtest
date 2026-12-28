"""Build the native game from your own cartridge dump (docs/PLAYTESTING.md).

usage: build_from_rom.py --rom PATH --ndsrecomp PATH [--out DIR] [--recipe DIR]
                         [--translator EXE] [--no-build] [--jobs N]

Steps, each checked before the next:
1. the ROM is the supported FFTA2 USA dump (size and sha256);
2. the ndsrecomp checkout is the pinned commit (source check, not a binary hash);
3. every input is prepared from the ROM, the translator and the recipe, then checked
   against the manifest. A Linux update can reuse a complete translated bank from
   the compiler mirror when all its files match the current recipe exactly;
4. the region blocks are stitched with tools/prepare_region_blocks.py and checked;
   the 172 MB ARM9 body is then cut into equal parts (tools/split_cpu0_body.py) so it
   compiles in parallel, and each part is checked;
5. the executable is compiled with tools/build_private_dev_boot.py (Release,
   software 3D, runtime IPO), from this checkout as it is. On Linux the parts are
   compiled instead of the one big file, with --jobs compilers at once; on Windows the
   tester route (--portable-toolchain) compiles the parts through the build plan.
   While the compiler runs, a "still compiling" line is printed every few minutes.

Nothing is downloaded and the ROM is only read. Output goes to --out (default
./ivalice-build next to this checkout's parent), never into the repository.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from python_command import python_command  # noqa: E402
import tester_recipe as R  # noqa: E402

REPO = Path(__file__).resolve().parent.parent
DEFAULT_RECIPE = REPO / 'release' / 'recipe-966'
EXE = 'nds_recompile.exe' if os.name == 'nt' else 'nds_recompile'


def say(*parts):
    print(time.strftime('%H:%M:%S'), *parts, flush=True)


def low_priority():
    if os.name == 'nt':
        return {'creationflags': 0x00004000}  # BELOW_NORMAL_PRIORITY_CLASS
    return {'preexec_fn': lambda: os.nice(5)}


def git(path, *args):
    return subprocess.run(['git', '-C', str(path), *args], capture_output=True, text=True, check=True).stdout.strip()


UPSTREAM_FILES = 'IVALICE_UPSTREAM_FILES.json'


def check_upstream_subset(path):
    """Playtest package: a file subset of the pinned ndsrecomp source, checked by SHA-256 (no git)."""
    record = json.loads((path / UPSTREAM_FILES).read_text(encoding='utf-8'))
    if record.get('commit') != R.NDSRECOMP_COMMIT:
        raise SystemExit('bundled ndsrecomp files are for commit %s; the recipe needs %s'
                         % (record.get('commit'), R.NDSRECOMP_COMMIT))
    for name, want in record['files'].items():
        f = path / name
        if not f.is_file() or hashlib.sha256(f.read_bytes()).hexdigest() != want:
            raise SystemExit('bundled ndsrecomp file missing or changed: ' + name)


def check_ndsrecomp(path):
    """Pinned commit by source. The only tolerated local edit is the documented MSVC shim."""
    if not (path / '.git').exists() and (path / UPSTREAM_FILES).is_file():
        return check_upstream_subset(path)
    try:
        head = git(path, 'rev-parse', 'HEAD')
    except (OSError, subprocess.CalledProcessError):
        raise SystemExit('ndsrecomp at %s is not a git clone; clone %s and check out %s'
                         % (path, R.NDSRECOMP_URL, R.NDSRECOMP_COMMIT))
    if head != R.NDSRECOMP_COMMIT:
        raise SystemExit('ndsrecomp is at %s; the recipe needs commit %s (git checkout %s; '
                         'git submodule update --init --recursive)' % (head, R.NDSRECOMP_COMMIT, R.NDSRECOMP_COMMIT[:7]))
    for line in git(path, 'submodule', 'status', '--recursive').splitlines():
        if line[:1] in ('-', '+', 'U'):
            raise SystemExit('ndsrecomp submodule not at its pinned revision: ' + line.strip()
                             + ' (run git submodule update --init --recursive)')
    dirty = [l for l in git(path, 'status', '--porcelain', '--untracked-files=no', '--ignore-submodules=all').splitlines()]
    if dirty:
        raise SystemExit('ndsrecomp has local source edits; the recipe needs a clean checkout: ' + '; '.join(dirty))


def find_translator(ndsrecomp, explicit):
    if explicit:
        return Path(explicit)
    default = ndsrecomp / 'recompiler' / 'build-ivalice' / EXE
    if default.is_file():
        return default
    found = sorted((ndsrecomp / 'recompiler').glob('build*/' + EXE))
    if found:
        return found[0]
    raise SystemExit('translator %s not found; build it first (docs/PLAYTESTING.md, step 3)' % EXE)


def translate(translator, work, entry, rom_files, patches):
    """Run the pinned translator for one bank in its own folder; return {name: bytes}."""
    bank = entry['bank']
    folder = Path(tempfile.mkdtemp(prefix='tr-', dir=work))
    try:
        config, binary = folder / 'bank.toml', folder / 'bank.bin'
        config.write_bytes(rom_files[entry['config']])
        binary.write_bytes(rom_files[entry['bin']])
        out = folder / 'out'
        out.mkdir()
        # Names inside its own folder: the translator cannot open a path with a letter such as é or Ł on Windows.
        result = subprocess.run([str(translator), '--config', config.name, '--bin', binary.name, '--out', out.name,
                                 '--bank', bank, *R.TRANSLATOR_FLAGS], capture_output=True, timeout=600, cwd=folder,
                                env=dict(os.environ, **R.TRANSLATOR_ENV), **low_priority())
        if result.returncode:
            raise RuntimeError('translator failed for %s: %s' % (bank, result.stdout[-400:] + result.stderr[-400:]))
        made = {}
        entries = None
        for name, rule in entry['files'].items():
            data = (out / name).read_bytes().replace(b'\r\n', b'\n')
            if rule.get('restrict'):
                if entries is None:
                    entries = R.toml_entries(rom_files[entry['config']].decode('utf-8'))
                text, _ = restrict_dispatch(data.decode('utf-8'), bank, entries)
                data = text.encode('utf-8')
            if rule.get('patch'):
                data = R.apply_line_patch(data, json.loads(patches[rule['patch']]))
            made[name] = R.apply_newlines(data, rule['newline'])
        return made
    finally:
        shutil.rmtree(folder, ignore_errors=True)


def restrict_dispatch(source, bank, entries):
    from extend_private_dev_boot import restrict_dispatch as restrict
    keyed = {(address, mode) for address, mode in entries}
    return restrict(source, bank, keyed)


def checked_write(path, data, entry, values, name):
    if entry.get('template_sha256'):
        got = R.sha256(R.scrub(data, values))
        want = entry['template_sha256']
        if R.template_matches(data, values, want):
            got = want  # Linux: one spelling per path, token form chosen by the exact hash
    else:
        got, want = R.sha256(data), entry['sha256']
    if got != want:
        raise SystemExit('MISMATCH %s: regenerated sha256 %s, recipe expects %s. Stopping; nothing will be built.'
                         % (name, got, want))
    path.write_bytes(data)


def read_recipe_archive(recipe, manifest):
    """Check the exact bytes that will be unpacked, even if the file changes during setup."""
    archive = (recipe / manifest['archive']).read_bytes()
    if R.sha256(archive) != manifest['archive_sha256']:
        raise SystemExit('recipe archive differs from its manifest')
    stored = R.read_tar(archive)
    expected = {name for name, entry in manifest['files'].items() if entry['kind'] == 'text'}
    expected.update(rule['patch'] for bank in manifest['banks']
                    for rule in bank['files'].values() if rule.get('patch'))
    missing = expected.difference(stored)
    if missing:
        raise SystemExit('recipe archive missing member: ' + min(missing))
    extra = stored.keys() - expected
    if extra:
        raise SystemExit('unexpected recipe archive member: ' + min(extra))
    return stored


def reuse_translation(source, output, bank, files):
    """Reuse only complete, byte-identical translations from the locked compiler mirror."""
    verified = {}
    for name in bank['files']:
        entry = files[name]
        if entry['kind'] != 'translate' or entry.get('bank') != bank['bank'] or entry.get('template_sha256'):
            return False
        path = source / name
        if path.name != name or path.suffix not in ('.c', '.h'):
            return False
        try:
            if path.is_symlink() or not path.is_file():
                return False
            data = path.read_bytes()
        except OSError:
            return False
        if R.sha256(data) != entry.get('sha256'):
            return False
        verified[name] = data

    # Use the verified bytes directly. A linked file could change underneath the new installation.
    for name, data in verified.items():
        (output / name).write_bytes(data)
    return bool(verified)


def regenerate(recipe, rom, ndsrecomp, translator, out, jobs, cached_source=None):
    manifest = R.load_manifest(recipe)
    stored = read_recipe_archive(recipe, manifest)
    header = R.verify_rom(rom)
    say('ROM verified (FFTA2 USA, sha256 ok)')
    devboot = out / 'DevBoot'
    pre, final = devboot / manifest['pre_package'], devboot / manifest['package']
    for folder in (pre, final):
        if folder.exists():
            raise SystemExit('output already exists: %s (choose a new --out or delete it)' % folder)
    devboot.mkdir(parents=True, exist_ok=True)
    roms = out / 'ROMs'
    roms.mkdir(exist_ok=True)
    rom_copy = roms / 'FFTA2_USA.nds'
    if not rom_copy.exists():
        try:
            os.link(rom, rom_copy)
        except OSError:
            shutil.copyfile(rom, rom_copy)
    R.verify_rom(rom_copy)
    values = {'@IVALICE_PRIVATE@': out.resolve(), '@IVALICE_NDSRECOMP@': ndsrecomp.resolve(),
              '@IVALICE_HOME@': (out / 'home').resolve()}
    pre.mkdir()
    files = manifest['files']
    made = {}
    with rom_copy.open('rb') as f:
        for name, entry in files.items():
            kind = entry['kind']
            if kind == 'rom':
                f.seek(entry['offset'])
                made[name] = f.read(entry['length'])
            elif kind == 'card_boot':
                made[name] = R.card_boot(header, R.ROM_SIZE)
            elif kind == 'text':
                made[name] = R.unscrub(stored[name], values)
            elif kind != 'translate' and kind != 'render':
                raise SystemExit('unknown recipe file kind %s for %s' % (kind, name))
    for name, entry in files.items():
        if entry['kind'] == 'render':
            made[name] = R.apply_newlines(R.render_inc(entry['array'], made[entry['source']], entry['style']),
                                          entry['newline'])
    for name, data in made.items():
        checked_write(pre / name, data, files[name], values, name)
    say('wrote %d ROM-derived and recipe files' % len(made))
    banks = manifest['banks']
    if cached_source is not None and not cached_source.is_symlink() and cached_source.is_dir():
        pending = [bank for bank in banks if not reuse_translation(cached_source, pre, bank, files)]
        say('reused %d/%d translated banks after checking every file' % (len(banks) - len(pending), len(banks)))
        banks = pending
    work = out / 'tmp-translate'
    work.mkdir(exist_ok=True)
    done = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = {pool.submit(translate, translator, work, entry, made, stored): entry for entry in banks}
        for future in concurrent.futures.as_completed(futures):
            for name, data in future.result().items():
                checked_write(pre / name, data, files[name], values, name)
            done += 1
            if done % 50 == 0 or done == len(banks):
                say('translated %d/%d banks' % (done, len(banks)))
    shutil.rmtree(work, ignore_errors=True)
    stitch = manifest['stitch']
    command = python_command(REPO / 'tools' / 'prepare_region_blocks.py', '--package', pre, '--out', final)
    for counts in stitch['counts']:
        command += ['--counts', str(pre / counts)]
    command += stitch['options']
    say('stitching region blocks')
    result = subprocess.run(command, capture_output=True, text=True, **low_priority())
    if result.returncode:
        raise SystemExit('region stitcher failed:\n' + result.stdout[-2000:] + result.stderr[-2000:])
    present = {p.name for p in final.iterdir() if p.is_file()}
    notes = crlf_files = 0
    for name, entry in manifest['stitched'].items():
        if name not in present:
            raise SystemExit('stitcher did not write ' + name)
        data = (final / name).read_bytes()
        got = R.sha256(R.scrub(data, values)) if entry.get('template_sha256') else R.sha256(data)
        want = entry.get('template_sha256') or entry['sha256']
        if got != want and os.name != 'nt' and b'\r' not in data:
            # The stitcher writes text files with the platform's line ends; the recipe records the Windows
            # (CRLF) bytes. Give the file the Windows line ends so the package is byte-identical, then check.
            crlf = R.apply_newlines(data, 'crlf')
            ok = (R.template_matches(crlf, values, want) if entry.get('template_sha256')
                  else R.sha256(crlf) == want)
            if ok:
                (final / name).write_bytes(crlf)
                data, got, crlf_files = crlf, want, crlf_files + 1
        if got != want and entry.get('template_sha256') and R.template_matches(data, values, want):
            got = want  # Linux: one spelling per path, token form chosen by the exact hash
        if got != want:
            if entry.get('metadata'):
                say('note: %s (metadata, not compiled) differs from the reference: %s' % (name, got))
                notes += 1
                continue
            raise SystemExit('MISMATCH %s after stitching: %s, recipe expects %s' % (name, got, want))
    if crlf_files:
        say('%d stitched text file(s) given Windows line ends (CRLF) to match the recipe bytes' % crlf_files)
    say('all %d compiled package files match the recipe; %d metadata note(s)'
        % (len(files) + len(manifest['stitched']) - notes, notes))
    split = manifest.get('split')
    if split:
        split_body(final, split)
    return devboot, final


def split_body(final, split):
    """Cut the 172 MB ARM9 body into equal parts so they compile in parallel (tools/split_cpu0_body.py).

    The parts are the same functions, byte for byte; each part's sha256 is checked against the recipe."""
    import split_cpu0_body as S
    if split.get('bank') != S.BANK:
        raise SystemExit('recipe split section names an unknown bank: %s' % split.get('bank'))
    hashes = S.write_parts(final, split['parts'])
    for name, want in split['files'].items():
        if hashes.get(name) != want['sha256']:
            raise SystemExit('MISMATCH %s after splitting: %s, recipe expects %s' % (name, hashes.get(name), want['sha256']))
    if set(hashes) != set(split['files']):
        raise SystemExit('split parts differ from the recipe list')
    say('split %s into %d parts; all match the recipe' % (S.BODY, len(hashes)))


HEARTBEAT_SECONDS = 300
# Linux: the generated guest code (dev_cpu0/dev_cpu1) at -O1 instead of -O2. On the Legion this halves its
# compile time (GNU as no longer relaxes -O2's alignment padding); identity is unchanged and game speed is
# the same or slightly better (docs/DEV_LOG.md, 2026-12-12). The hand-written runtime stays at -O2.
LINUX_GENERATED_OPT = '-O1'


def compile_progress(log):
    """Last progress mark in a CMake build log ('[ 96%]' from make, '[812/1160]' from ninja), or ''."""
    try:
        with open(log, 'rb') as f:
            f.seek(0, os.SEEK_END)
            f.seek(max(0, f.tell() - 65536))
            tail = f.read().decode('utf-8', 'replace')
    except OSError:
        return ''
    marks = re.findall(r'^\[ *([0-9]+%|[0-9]+/[0-9]+)\]', tail, re.M)
    return marks[-1] if marks else ''


def stop_build_group(process):
    """Give the private build group time to exit before releasing the wrapper's lock."""
    # Do not reap the group leader until after the final signal. That keeps its
    # PID reserved even if a compiler is slower to stop than its parent.
    try:
        os.killpg(process.pid, signal.SIGTERM)
        time.sleep(1)
        os.killpg(process.pid, signal.SIGKILL)
    except ProcessLookupError:
        pass
    process.wait()


def wait_for_cached_builder(process, timeout):
    """Observe the Linux builder's exit without freeing its process group ID."""
    deadline = time.monotonic() + timeout
    while True:
        exit_info = os.waitid(os.P_PID, process.pid, os.WEXITED | os.WNOWAIT | os.WNOHANG)
        if exit_info is not None:
            if exit_info.si_code != os.CLD_EXITED or exit_info.si_status != 0:
                # A failed builder may have left a compiler writing to our cache.
                stop_build_group(process)
            return process.wait()
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise subprocess.TimeoutExpired(process.args, timeout)
        time.sleep(min(0.2, remaining))


def run_with_heartbeat(command, what, log=None, every=HEARTBEAT_SECONDS, cache_lock=None):
    """Run a long compile step and say it is still working every `every` seconds, so a long
    step (one big file can take an hour on a handheld) never looks frozen. Returns the exit code."""
    started = time.time()
    options = low_priority()
    cached = cache_lock is not None and os.name == 'posix'
    watch_group = cached and sys.platform.startswith('linux') and hasattr(os, 'waitid')
    if cached:
        # Keep the flock alive if the wrapper disappears before the builder exits.
        # A retry must never mistake a live compiler workspace for a stale one.
        options.update(pass_fds=(cache_lock.fileno(),), start_new_session=True)
    process = None
    stop_requested = False

    def request_stop(signum, frame):
        nonlocal stop_requested
        stop_requested = True
        if process is not None:
            raise SystemExit(128 + signum)

    if cached:
        previous = signal.signal(signal.SIGTERM, request_stop)
    try:
        process = subprocess.Popen(command, **options)
        if stop_requested:
            raise SystemExit(128 + signal.SIGTERM)
        while True:
            try:
                if watch_group:
                    return wait_for_cached_builder(process, every)
                return process.wait(timeout=every)
            except subprocess.TimeoutExpired:
                mark = compile_progress(log) if log else ''
                say('still %s: %d min so far%s' % (what, (time.time() - started) // 60, ', at ' + mark if mark else ''))
    except BaseException:
        if process is None:
            raise
        if cached and process.returncode is None:
            signal.signal(signal.SIGTERM, signal.SIG_IGN)
            stop_build_group(process)
        elif not cached:
            process.terminate()
        raise
    finally:
        if cached:
            signal.signal(signal.SIGTERM, previous)


def split_copy_banks(final):
    """Linux: cut the large overlay-copy banks into ~6 MB parts too (tools/split_cpu0_body.py; each split
    is joined back and compared with its recipe-checked bank). -> ['bank=N', ...] for the compiler."""
    import split_cpu0_body as S
    plan = S.plan_bank_parts(final)
    done = S.write_bank_parts(final, plan)
    if done:
        say('split %d large copy banks into %d parts (%d kept whole); each joins back to its checked bank'
            % (len(done), sum(plan[bank] for bank in done), len(plan) - len(done)))
    return ['%s=%d' % (bank, plan[bank]) for bank in done]


CACHE_MARKER = 'IVALICE_SETUP_CACHE'


def sync_tree(src, dst):
    """Make dst a byte copy of src (no hidden folders, no __pycache__). Files whose bytes are unchanged keep
    their old time stamps, so the build only recompiles what really changed; changed files are rewritten."""
    wanted = set()
    for path in sorted(src.rglob('*')):
        rel = path.relative_to(src)
        if any(part.startswith('.') or part == '__pycache__' for part in rel.parts) or not path.is_file():
            continue
        wanted.add(rel)
        target = dst / rel
        data = path.read_bytes()
        if not (target.is_file() and not target.is_symlink() and target.read_bytes() == data):
            target.parent.mkdir(parents=True, exist_ok=True)
            if target.is_symlink() or target.exists():
                target.unlink()
            target.write_bytes(data)
        shutil.copymode(path, target)
    for path in sorted(dst.rglob('*'), reverse=True):
        rel = path.relative_to(dst)
        if path.is_file() and rel not in wanted:
            path.unlink()
        elif path.is_dir() and not any(path.iterdir()):
            path.rmdir()


def build_settings_identity():
    """CMake reads these when it first creates a build tree. Keep private values out of the stamp."""
    names = ('CC', 'CXX', 'CFLAGS', 'CXXFLAGS', 'LDFLAGS', 'CMAKE_TOOLCHAIN_FILE',
             'CMAKE_GENERATOR', 'CMAKE_GENERATOR_PLATFORM', 'CMAKE_GENERATOR_TOOLSET')
    settings = {name: os.environ[name] for name in names if os.environ.get(name)}
    if not settings:
        return None  # Keep existing default installations incremental.
    for key in ('CC', 'CXX', 'CMAKE_TOOLCHAIN_FILE'):
        if key not in settings:
            continue
        try:
            if key == 'CMAKE_TOOLCHAIN_FILE':
                path = Path(settings[key])
            else:
                driver = shlex.split(settings[key])[0]
                path = Path(shutil.which(driver) or driver)
            if path.is_file():
                settings[key + '_file'] = [str(path.resolve()), R.sha256(path.read_bytes())]
        except (OSError, ValueError, IndexError):
            # Keep the raw selection in the digest. CMake diagnoses an invalid setting.
            continue
    return R.sha256(json.dumps(settings, sort_keys=True).encode('utf-8'))


DEFAULT_SETTINGS = 'build settings default\n'


def compiler_identity():
    """Text that changes whenever the C/C++ compiler, assembler, linker or CMake changes."""
    lines = []
    for tool in ('cc', 'c++', 'cmake'):
        try:
            lines.append(subprocess.run([tool, '--version'], capture_output=True, text=True).stdout.splitlines()[0])
        except (OSError, IndexError):
            lines.append(tool + ' missing')
    for prog in ('cc1', 'cc1plus', 'as', 'ld', 'lto1'):
        try:
            found = subprocess.run(['cc', '-print-prog-name=' + prog], capture_output=True, text=True).stdout.strip()
            path = Path(found) if os.path.isabs(found) else Path(shutil.which(found) or found)
            lines.append('%s %s' % (prog, R.sha256(path.read_bytes())))
        except OSError:
            lines.append(prog + ' missing')
    settings = build_settings_identity()
    suffix = 'build settings ' + settings + '\n' if settings else DEFAULT_SETTINGS
    return '\n'.join(lines) + '\n' + suffix


def compiler_matches(recorded, current, work):
    if recorded == current:
        return True
    # Older Setup versions did not record environment overrides. Only adopt
    # a legacy default build if CMake confirms the ordinary Linux settings.
    if recorded + DEFAULT_SETTINGS != current:
        return False
    try:
        entries = (work / 'build' / 'CMakeCache.txt').read_text().splitlines()
    except (OSError, UnicodeError):
        return False
    values = {}
    for line in entries:
        if line and not line.startswith(('#', '//')) and '=' in line:
            key, value = line.split('=', 1)
            values[key.partition(':')[0]] = value
    for language, driver in (('C', 'cc'), ('CXX', 'c++')):
        expected = shutil.which(driver)
        if not expected or values.get('CMAKE_' + language + '_COMPILER') != expected:
            return False
    flags = ('CMAKE_C_FLAGS', 'CMAKE_CXX_FLAGS', 'CMAKE_EXE_LINKER_FLAGS')
    return (all(values.get(key) == '' for key in flags)
            and not values.get('CMAKE_TOOLCHAIN_FILE')
            and values.get('CMAKE_GENERATOR') == 'Unix Makefiles')


def start_afresh(cache, reason):
    """Empty the reusable build folder; only cache/work, inside the marked cache folder."""
    say('setup cache: starting from scratch (%s)' % reason)
    (cache / 'compiler.txt').unlink(missing_ok=True)  # stopped while emptying it: the next setup empties it too
    shutil.rmtree(cache / 'work', ignore_errors=True)
    if (cache / 'work').exists():
        raise SystemExit('the folder %s could not be emptied. Delete it and run Setup again' % (cache / 'work'))


def tidy_cache(cache, final):
    """Make cache/work/source hold the files of this version's package only.

    It is a copy of the package an earlier setup compiled. A version with fewer code banks (an older one, or a
    newer one that dropped a bank) would find files there that it does not have, and
    build_private_dev_boot.py refuses those: a left-over header could be compiled in."""
    source = cache / 'work' / 'source'
    if not source.is_dir():
        return
    current = {path.name for path in final.iterdir() if path.is_file()}
    left = [path for path in sorted(source.iterdir()) if path.name not in current]
    if source.is_symlink() or any(path.is_symlink() or not path.is_file() for path in source.iterdir()):
        start_afresh(cache, 'it holds something Setup did not put there')
        (cache / 'compiler.txt').write_text(compiler_identity())
        return
    for path in left:
        path.unlink()
    if left:
        say('setup cache: removed %d file(s) of another version' % len(left))


def open_cache(cache):
    """Prepare the setup cache folder (outside the install): one setup at a time (lock), and the reusable
    build folder is emptied when the compiler changed or an earlier setup stopped midway. -> lock handle."""
    cache.mkdir(parents=True, exist_ok=True)
    if any(cache.iterdir()) and not (cache / CACHE_MARKER).is_file():
        raise SystemExit('the folder %s holds files that are not from Setup, so it was left alone. Move them '
                         'somewhere else and run Setup again' % cache)
    linked = [name for name in ('repo', 'ndsrecomp', 'work') if (cache / name).is_symlink()]
    if linked:
        raise SystemExit('%s is a link to another folder, so it was left alone. Remove the link and run Setup again'
                         % (cache / linked[0]))
    (cache / CACHE_MARKER).write_text(
        'Project Ivalice setup cache: clear only after all installations and compilers stop. '
        'The next installation will take longer.\n')
    handle = (cache / 'setup.lock').open('w')
    if os.name != 'nt':
        import fcntl
        try:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            handle.close()
            raise SystemExit('another setup is using %s. Wait until it is done and run Setup again' % cache)
    work, stamp = cache / 'work', cache / 'compiler.txt'
    identity = compiler_identity()
    reason = None
    if (work / 'BUILD_IN_PROGRESS').exists() or work.exists() and not (work / 'MANAGED_BY_IVALICE').is_file():
        reason = 'an earlier setup stopped midway'
    elif stamp.is_file() and not compiler_matches(stamp.read_text(), identity, work):
        reason = 'the compiler changed'
    elif not stamp.is_file() and work.exists():
        reason = 'no compiler record'
    if reason:
        start_afresh(cache, reason)
    elif work.exists():
        say('setup cache: reusing earlier compiled files from', cache)
    stamp.write_text(identity)
    return handle


def compile_package(devboot, final, ndsrecomp, jobs=2, cpu0_parts=0, linux=os.name != 'nt', split_banks=(),
                    repo=REPO, workspace=None, cache_lock=None):
    command = [sys.executable, '-B', str(repo / 'tools' / 'build_private_dev_boot.py'), '--package', str(final),
               '--private-root', str(devboot), '--source', str(ndsrecomp), '--configuration', 'Release',
               '--software-3d', '--runtime-ipo', '--label', 'native-build-01']
    if linux:
        # Linux/SteamOS: the game window, sound and gamepads come from SDL2 (runtime/dev_window_sdl.cpp).
        # Without it the game builds but can only run headless. SDL2 development files must be installed.
        command.append('--sdl-window')
        # The ARM9 body as equal parts (split_body above), compiled side by side instead of one
        # 172 MB file on one core; and as many compilers at once as the caller asked for.
        command += ['--jobs', str(max(1, jobs)), '--generated-opt=' + LINUX_GENERATED_OPT]
        if cpu0_parts:
            command += ['--cpu0-parts', str(cpu0_parts)]
        for entry in split_banks:
            command += ['--split-bank', entry]
    if workspace is not None:
        command += ['--workspace', str(workspace)]
        say('compiling (this takes a while): %d jobs%s'
            % (max(1, jobs), ', ARM9 body as %d parts' % cpu0_parts if cpu0_parts else ''))
    else:
        say('compiling (this takes a while)')
    code = run_with_heartbeat(command, 'compiling', final / 'native-build-01' / 'build.log',
                              cache_lock=cache_lock)
    if code:
        raise SystemExit('compile failed; see %s' % (final / 'native-build-01' / 'build.log'))
    exe = final / 'native-build-01' / ('ivalice_dev_boot' if linux else 'ivalice_dev_boot.exe')
    say('built', exe)
    return exe


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--rom', type=Path, required=True)
    ap.add_argument('--ndsrecomp', type=Path, required=True)
    ap.add_argument('--out', type=Path, default=REPO.parent / 'ivalice-build')
    ap.add_argument('--recipe', type=Path, default=DEFAULT_RECIPE)
    ap.add_argument('--translator', type=Path)
    ap.add_argument('--no-build', action='store_true', help='regenerate and check the package only')
    ap.add_argument('--jobs', type=int, default=4)
    ap.add_argument('--portable-toolchain', type=Path,
                    help='compile with this llvm-mingw folder (tools/build_game_portable.py) instead of CMake/MSVC')
    ap.add_argument('--cache', type=Path,
                    help='keep compiled files in this folder (outside the install) and reuse them next time: '
                         'a new version then recompiles only the files whose source changed')
    a = ap.parse_args(argv)
    out = a.out.resolve()
    if out == REPO or REPO in out.parents:
        raise SystemExit('--out must be outside the repository (game-derived files never go into git)')
    started = time.time()
    ndsrecomp = a.ndsrecomp.resolve()
    check_ndsrecomp(ndsrecomp)
    repo, workspace, cache_lock = REPO, None, None
    if a.cache and not a.no_build:
        if a.portable_toolchain:
            raise SystemExit('--cache works with the CMake route only')
        cache = Path(os.path.abspath(a.cache))
        if cache in (out, REPO) or out in cache.parents or REPO in cache.parents or cache in out.parents:
            raise SystemExit('--cache must be a folder of its own, outside --out and the game folder')
        cache_lock = open_cache(cache)
        # Same paths every time: the game source and translator are mirrored into the cache, so the
        # compiler commands do not change between versions and unchanged objects stay valid.
        sync_tree(REPO, cache / 'repo')
        sync_tree(ndsrecomp, cache / 'ndsrecomp')
        repo, ndsrecomp, workspace = cache / 'repo', cache / 'ndsrecomp', cache / 'work'
    translator = find_translator(ndsrecomp, a.translator)
    say('ndsrecomp checkout ok; translator', translator)
    cached_source = workspace / 'source' if workspace is not None and sys.platform.startswith('linux') else None
    devboot, final = regenerate(a.recipe.resolve(), a.rom.resolve(), ndsrecomp, translator, out,
                                max(1, a.jobs), cached_source=cached_source)
    cpu0_parts = (R.load_manifest(a.recipe.resolve()).get('split') or {}).get('parts', 0)
    say('package ready in %.0f s: %s' % (time.time() - started, final))
    if a.no_build:
        return
    if a.portable_toolchain:
        command = python_command(REPO / 'tools' / 'build_game_portable.py', '--package', final,
                                 '--upstream', ndsrecomp, '--toolchain', a.portable_toolchain.resolve(),
                                 '--build', out / 'portable-build', '--jobs', max(1, a.jobs))
        code = run_with_heartbeat(command, 'compiling')
        if code:
            raise SystemExit('portable compile failed (exit %d)' % code)
    else:
        linux = os.name != 'nt'
        banks = split_copy_banks(final) if linux else ()
        if workspace is not None:
            tidy_cache(cache, final)
        compile_package(devboot, final, ndsrecomp, max(1, a.jobs), cpu0_parts if linux else 0,
                        split_banks=banks, repo=repo, workspace=workspace, cache_lock=cache_lock)
    # Widescreen panels: names the game does not keep in memory (the battle laws), read from this cartridge dump
    # into a private file beside the game (tools/make_widescreen_assets.py). Optional: without it the viewer keeps
    # its previous panels, so a failure here never fails the build.
    assets = subprocess.run(python_command(REPO / 'tools' / 'make_widescreen_assets.py', '--rom', a.rom.resolve(),
                                           '--out', final / 'wide-assets.ivwa'), **low_priority())
    say('widescreen assets', 'written' if assets.returncode == 0 else 'skipped (exit %d)' % assets.returncode)
    catalog = subprocess.run(python_command(REPO / 'tools' / 'make_clan_quest_catalog.py', '--rom', a.rom.resolve(),
                                            '--out', final / 'clan-quests.bin'), **low_priority())
    say('Clan quest previews', 'written' if catalog.returncode == 0 else 'skipped')
    say('total %.0f s' % (time.time() - started))


if __name__ == '__main__':
    main()
