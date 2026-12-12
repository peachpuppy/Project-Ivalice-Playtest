"""Compact obsolete DevBoot compiler artifacts; preserve all diagnostic evidence.

Standalone invocation is a dry run unless --apply is explicit. No ROM access.
"""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import ivalice_paths

DEFAULT_ROOT = ivalice_paths.DEVBOOT
PINS = frozenset('startup-20261111-' + str(n) for n in (312, 329, 340, 341)) | {
    'startup-20261114-366', 'startup-20261115-371',
    'startup-20261116-381',  # Same-executable off/direct measurement evidence.
    'startup-20261116-396',  # Prior checked player and independently copied owner seed.
    'startup-20261116-400',  # Unit Info/backout player;396 and371 remain fallbacks.
    'startup-20261116-402',  # Reversible Equipment rollback; exact400 also retained.
    'startup-20261116-405',  # Verified job-change/restoration rollback.
    'startup-20261116-407',  # Reviewed R2 additions and no-fee quest cancellation player.
    'startup-20261117-408',  # RAM A/B and phase profile evidence; no demonstrated speed gain.
    'startup-20261118-409',  # Matched pre-DMA parent executable and immutable game inputs.
    'startup-20261118-410',  # DMA candidate and four-run equivalence/performance evidence.
    'startup-20261118-412',  # Runtime IPO off reference; immutable measured comparison.
    'startup-20261118-413',  # Runtime IPO on and native gameplay/save checkpoints.
    'startup-20261118-415',  # Measured RTC improvement and exact player rollback.
    'startup-20261118-424',  # Verified Auction Areas repair and exact player rollback.
    'startup-20261118-426',  # Finale entry repairs and installed owner-save player.
}
PACKAGE = re.compile(r'startup-[0-9]{8}-[0-9]+')
BANK = re.compile(r'(?:wram|copy)_cpu[01]_[0-9]+')
LOCK = '.ivalice-retention.lock'


def checked(path, root=None):
    path = Path(path).absolute()
    if root is not None and path != root and root not in path.parents:
        raise ValueError('path outside explicit DevBoot root')
    for part in (path, *path.parents):
        if part.exists() or part.is_symlink():
            info = part.lstat()
            if stat.S_ISLNK(info.st_mode) or getattr(info, 'st_file_attributes', 0) & 0x400:
                raise ValueError('symlink/reparse paths are not allowed')
    if path.resolve() != path:
        raise ValueError('non-canonical path')
    return path


def root_path(root):
    root = checked(root)
    if root.name != 'DevBoot' or not root.is_dir():
        raise ValueError('existing explicit DevBoot directory required')
    return root


def pid_alive(pid):
    """True unless the process is known to have exited. Unknown answers count as alive."""
    if pid <= 0:
        return False
    if os.name == 'nt':
        import ctypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.OpenProcess.restype = ctypes.c_void_p
        handle = kernel.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:
            return ctypes.get_last_error() != 87  # ERROR_INVALID_PARAMETER: no such process
        try:
            code = ctypes.c_ulong()
            if not kernel.GetExitCodeProcess(ctypes.c_void_p(handle), ctypes.byref(code)):
                return True
            return code.value == 259  # STILL_ACTIVE
        finally:
            kernel.CloseHandle(ctypes.c_void_p(handle))
    try:
        os.kill(pid, 0)  # Signal 0 only checks existence on POSIX.
    except ProcessLookupError:
        return False
    except OSError:
        return True
    return True


def lock_holder(path):
    try:
        text = path.read_text().strip()
    except OSError:
        return None
    return int(text) if text.isdigit() else None


@contextmanager
def exclusive(root):
    root = root_path(root)
    lock = root / LOCK
    try:
        out = lock.open('x')
    except FileExistsError:
        # A holder that crashed inside this short section leaves the file behind.
        # Replace it only when its recorded process has certainly exited.
        holder = lock_holder(lock)
        if holder is None or holder == os.getpid() or pid_alive(holder):
            raise
        lock.unlink()
        out = lock.open('x')
    with out:
        out.write(str(os.getpid()))
    try:
        yield root
    finally:
        lock.unlink()


_held_leases = set()


@contextmanager
def activity(root, label):
    """Register a run/build/preparation before starting it; stale leases block cleanup safely."""
    root = root_path(root)
    if label not in ('run', 'build', 'prepare'):
        raise ValueError('known activity kind required')
    with exclusive(root):
        lease = root / ('.ivalice-active-' + label + '-' + str(os.getpid()) + '.lock')
        if lease.exists() and lease not in _held_leases:
            # The name holds this process's own id, so no live process can own it:
            # an earlier session with the same id (common under Wine/Proton) crashed.
            lease.unlink()
        with lease.open('x') as out:
            out.write(str(os.getpid()))
        _held_leases.add(lease)
    try:
        yield
    finally:
        _held_leases.discard(lease)
        lease.unlink()


def process_busy():
    """Conservative global process check; inability to inspect is an error."""
    names = {'ivalice_dev_boot.exe', 'ivalice_dev_boo', 'ivalice_dev_boot',
             'nds_recompile.exe', 'nds_recompile', 'cmake.exe', 'cmake',
             'cl.exe', 'link.exe', 'msbuild.exe', 'cc1', 'cc1plus'}
    if os.name == 'nt':
        script = "$ErrorActionPreference='Stop'; Get-CimInstance Win32_Process | Select-Object -ExpandProperty Name"
        result = subprocess.run(['powershell', '-NoProfile', '-NonInteractive', '-Command', script],
                                capture_output=True, text=True, timeout=30, check=True)
        return any(line.strip().lower() in names for line in result.stdout.splitlines())
    proc = Path('/proc')
    if not proc.is_dir():
        raise ValueError('process inspection unavailable; cleanup refused')
    for entry in proc.iterdir():
        if entry.name.isdigit():
            try:
                if (entry / 'comm').read_text().strip().lower() in names:
                    return True
            except FileNotFoundError:
                pass  # A process exited during the inventory.
    return False


def idle(root):
    if list(root.glob('.ivalice-active-*.lock')):
        raise ValueError('active or stale run/build lease; cleanup refused')
    for child in root.iterdir():
        checked(child, root)
        if child.is_dir() and (child / 'BUILD_IN_PROGRESS').exists():
            raise ValueError('build lock present; cleanup refused')


def overlay_proof_files(root, packages, keep):
    """Retain only inputs reopened by the ARM9 inline-switch proof verifier.

    Reports may be inherited from an older package. Never interpret arbitrary
    metadata paths as package pins, and never retain that package's build tree.
    """
    available = set(packages)
    protected, visited, visiting = set(), set(), set()
    documents, images = {}, {}
    kinds = {'observed_frontier_cfg_entry': ('observed-overlay-root.json', 'ivalice-observed-overlay-root-v1'),
             'static_field_callback_cfg_entry': ('inline-switch-batch.json', 'ivalice-inline-switch-batch-v1'),
             'inline_switch_case_cfg_entry': ('inline-switch-batch.json', 'ivalice-inline-switch-batch-v1'),
             'reviewed_r2_callback_cfg_entry': ('r2-callback-roots.json', 'ivalice-reviewed-r2-callback-roots-v1')}
    identity = ('overlay_table_index', 'overlay_id', 'file_id', 'overlay_sha256',
                'runtime_start', 'size', 'source_rom_offset')

    def required(path):
        path = checked(path, root)
        if not path.is_file():
            raise ValueError('overlay proof input missing; cleanup refused: ' + str(path))
        protected.add(path)
        return path

    def read_json(path):
        if path in documents:
            return documents[path]
        preparation = path.name == 'preparation.json'
        with required(path).open('rb') as stream:
            raw = stream.read() if preparation else stream.read(4 * 1024 * 1024 + 1)
        if not preparation and len(raw) > 4 * 1024 * 1024:
            raise ValueError('bounded overlay proof metadata required')
        value = json.loads(raw)
        if not isinstance(value, dict):
            raise ValueError('overlay proof object required')
        documents[path] = value, raw
        return documents[path]

    def image_digest(path):
        if path not in images:
            digest = hashlib.sha256()
            with required(path).open('rb') as stream:
                for block in iter(lambda: stream.read(1024 * 1024), b''):
                    digest.update(block)
            images[path] = digest.digest()
        return images[path]

    def package_path(path):
        path = checked(path, root)
        if path not in available:
            raise ValueError('overlay proof parent must be a genuine prepared package')
        return path

    def visit(package, full=False, depth=0):
        token = package, full
        if package in visiting or depth >= 16:
            raise ValueError('overlay proof parent cycle/depth; cleanup refused')
        if token in visited:
            return
        visiting.add(package)
        meta, _ = read_json(package / 'preparation.json')
        if full:
            for name in ('image0.bin', 'cpu0.toml', 'authored_cpu0.c', 'authored_cpu0_dispatch.c'):
                required(package / name)
            for bank in meta.get('extra_banks', []):
                if type(bank.get('cpu')) is not int or bank['cpu'] != 0:
                    continue
                if bank.get('source_kind') not in ('resident_initial_image', 'owned_rom_overlay'):
                    continue
                if bank['source_kind'] == 'owned_rom_overlay' and any(k not in bank for k in identity):
                    continue  # Verifier records legacy identity-only uncertainty; opens no files.
                name = bank['id']
                if not re.fullmatch(r'copy_cpu0_[0-9]+', name):
                    raise ValueError('unexpected ARM9 proof bank identifier')
                for suffix in ('.bin', '.toml', '_dispatch.c'):
                    required(package / (name + suffix))
                # Registration-only overlays contribute dispatch keys, never a
                # generated source body, to the parent's recomputed inventory.
                if (bank['source_kind'] == 'resident_initial_image'
                        or bank.get('root_evidence_kind') == 'static_loader_direct_entry'
                        or bank.get('root_evidence_kind') in kinds):
                    required(package / (name + '.c'))
        for bank in meta.get('extra_banks', []):
            kind = bank.get('root_evidence_kind')
            if kind not in kinds:
                continue
            if (type(bank.get('cpu')) is not int or bank['cpu'] != 0
                    or bank.get('source_kind') != 'owned_rom_overlay'
                    or not re.fullmatch(r'copy_cpu0_[0-9]+', bank['id'])):
                raise ValueError('known overlay proof requires an explicit ARM9 overlay bank')
            filename, schema = kinds[kind]
            evidence = checked(bank['evidence'], root)
            if evidence.name != filename or evidence.parent not in available:
                raise ValueError('known overlay proof report must belong to a prepared package')
            report, _ = read_json(evidence)
            if report.get('schema') != schema:
                raise ValueError('known overlay proof schema differs')
            expected = {k: bank[k] for k in identity}
            if kind == 'observed_frontier_cfg_entry':
                if report.get('identity') != expected:
                    raise ValueError('observed overlay proof identity differs')
            elif kind == 'reviewed_r2_callback_cfg_entry':
                if report.get('identity') != expected or report.get('bank') != bank['id']:
                    raise ValueError('reviewed R2 proof bank identity differs')
                request, request_bytes = read_json(checked(report['request_path'], root))
                review, review_bytes = read_json(checked(request['independent_review'], root))
                if (request != report.get('request')
                        or hashlib.sha256(request_bytes).hexdigest() != report.get('request_sha256')
                        or hashlib.sha256(review_bytes).hexdigest() != report.get('review_sha256')
                        or request.get('independent_review_sha256') != report.get('review_sha256')
                        or review.get('resident_sha256') != image_digest(package / 'image0.bin').hex()
                        or review.get('callee') != request.get('contract', {}).get('callee')):
                    raise ValueError('reviewed R2 request/review binding differs')
            elif len([g for g in report.get('groups', [])
                      if g.get('id') == bank['id'] and g.get('identity') == expected]) != 1:
                raise ValueError('inline batch proof bank identity differs')
            parent = package_path(report['parent'])
            if parent == evidence.parent:
                raise ValueError('overlay proof cannot name its own package as parent')
            prior, before = read_json(parent / 'preparation.json')
            if prior.get('ROM_sha256') != meta.get('ROM_sha256'):
                raise ValueError('overlay proof parent ROM binding differs')
            # The verifier compares the original resident bytes at each edge.
            if image_digest(parent / 'image0.bin') != image_digest(package / 'image0.bin'):
                raise ValueError('overlay proof parent resident image differs')
            if kind in ('inline_switch_case_cfg_entry', 'static_field_callback_cfg_entry', 'reviewed_r2_callback_cfg_entry'):
                if hashlib.sha256(before).hexdigest() != report.get('parent_preparation_sha256'):
                    raise ValueError('inline batch immutable parent binding differs')
                visit(parent, full=True, depth=depth + 1)
            else:
                run = checked(report['origin_run'], root)
                observation = checked(report['evidence'], root)
                origin = run.parent
                if origin != parent or 'observation_lineage' in report:
                    from private_overlay_lineage import bind_lineage
                    package_path(origin)
                    if ('guard_cases' in report or report.get('observation_lineage') !=
                            bind_lineage(parent, origin, run, observation, root, required=required)):
                        raise ValueError('observed predecessor provenance or guard proof differs')
                if (not re.fullmatch(r'run-[0-9]+', run.name)
                        or observation.parent not in available or observation.suffix != '.json'):
                    raise ValueError('observed proof run/evidence path differs')
                process, _ = read_json(run / 'process.json')
                observed, _ = read_json(observation)
                required(run / 'stderr.log')
                if (process.get('status') != 'RETURNED' or process.get('exit') != 86
                        or observed.get('observation_kind') != 'live_frontier_prefix'
                        or observed.get('origin_run') != str(run)
                        or any(observed.get(k) != v for k, v in expected.items())):
                    raise ValueError('observed proof retained run/identity differs')
                # native-copy.json is opened only by the matched-copy prefix path.
                if 'native copy mapping unresolved available=' not in (run / 'stderr.log').read_text():
                    required(origin / 'cpu0.toml')
                    read_json(run / 'native-copy.json')
                elif (origin / 'cpu0.toml').exists():
                    required(origin / 'cpu0.toml')
                if report.get('guard_cases'):
                    if hashlib.sha256(before).hexdigest()!=report['guard_cases'].get('source_preparation_sha256'):
                        raise ValueError('observed guarded-source parent binding differs')
                    visit(parent,full=True,depth=depth+1)
        visiting.remove(package)
        visited.add(token)

    for package in packages:
        if package.name in keep:
            visit(package)
    return protected


def plan(root, active, keep_recent=5, pins=()):
    root = root_path(root)
    active = checked(active, root)
    if active.parent != root or not PACKAGE.fullmatch(active.name) or not (active / 'preparation.json').is_file():
        raise ValueError('selected active prepared package required')
    if not 3 <= keep_recent <= 100:
        raise ValueError('keep_recent must be 3..100')
    checked(active / 'preparation.json', root)
    pins = set(PINS) | set(pins)
    if any(not PACKAGE.fullmatch(x) for x in pins):
        raise ValueError('pins must be package basenames')
    packages = []
    for child in root.iterdir():
        checked(child, root)
        if child.is_dir() and PACKAGE.fullmatch(child.name) and (child / 'preparation.json').is_file():
            checked(child / 'preparation.json', root)
            packages.append(child)
    packages.sort(key=lambda p: (p.name.split('-')[1], int(p.name.split('-')[2])))
    keep = pins | {p.name for p in packages[-keep_recent:]} | {active.name}
    protected = overlay_proof_files(root, packages, keep)
    files = []
    for package in packages:
        if package.name in keep:
            continue
        meta = json.loads((package / 'preparation.json').read_text())
        names = set()
        for bank in meta.get('extra_banks', []):
            key = bank['id']
            if not BANK.fullmatch(key):
                raise ValueError('unexpected bank identifier; cleanup refused')
            names.update(key + s for s in ('.bin', '.toml', '.c', '_dispatch.c', '.h', '_identity.c'))
        for cpu in (0, 1):
            names.update((f'image{cpu}.bin', f'image{cpu}.inc', f'cpu{cpu}.toml',
                          f'cpu{cpu}_identity.c', f'authored_cpu{cpu}.c',
                          f'authored_cpu{cpu}_dispatch.c', f'authored_cpu{cpu}.h'))
        children = list(package.iterdir())
        # Compacted packages retain metadata, but no longer have most bank files.
        # Inventory once; still validate every child and every actual candidate.
        present = {os.path.normcase(child.name) for child in children}
        candidates = [package / name for name in names if os.path.normcase(name) in present]
        for child in children:
            checked(child, root)
            if not child.is_dir():
                continue
            native = re.fullmatch(r'native-build-[0-9]+', child.name) and (child / 'build.json').is_file()
            cmake = re.fullmatch(r'build(?:[-_][A-Za-z0-9_-]+)?', child.name) and (child / 'CMakeCache.txt').is_file()
            if not (native or cmake):
                continue
            for base, dirs, leaves in os.walk(child, followlinks=False):
                for name in dirs + leaves:
                    checked(Path(base) / name, root)
                for name in leaves:
                    f = Path(base) / name
                    if (native and f.name in ('ivalice_dev_boot.exe', 'ivalice_dev_boot')) or (cmake and f.suffix.lower() in
                            {'.obj', '.o', '.exe', '.pdb', '.ilk', '.pch', '.a', '.lib', '.so', '.dll'}):
                        candidates.append(f)
        for f in sorted(candidates):
            checked(f, root)
            if f in protected:
                continue
            if f.is_file():
                info = f.stat()
                files.append(dict(path=str(f.relative_to(root)), bytes=info.st_size, mtime_ns=info.st_mtime_ns))
    return dict(version=1, root=str(root), active=active.name, kept=sorted(keep),
                files=files, bytes=sum(f['bytes'] for f in files))


def retain(root, active, *, apply=False, manifest=None, keep_recent=5, pins=(), busy_probe=None):
    root = root_path(root)
    with exclusive(root):
        idle(root)
        if (busy_probe or process_busy)():
            raise ValueError('native/compiler process active; cleanup refused')
        report = plan(root, active, keep_recent, pins)
        if not apply:
            return report
        if manifest is None:
            raise ValueError('fresh deletion manifest required')
        manifest = checked(manifest, root)
        if manifest.suffix != '.jsonl' or manifest.parent == root or not re.fullmatch(r'run-[0-9]+', manifest.parent.name):
            raise ValueError('manifest must be a fresh .jsonl in a preserved run directory')
        idle(root)
        if (busy_probe or process_busy)():
            raise ValueError('native/compiler process appeared during planning; cleanup refused')
        with manifest.open('x', encoding='utf-8') as log:
            log.write(json.dumps(dict(event='plan', **report)) + '\n'); log.flush(); os.fsync(log.fileno())
            for index, row in enumerate(report['files']):
                if index % 128 == 0:
                    idle(root)
                    log.flush(); os.fsync(log.fileno())
                f = checked(root / row['path'], root)
                info = f.stat()
                if not f.is_file() or info.st_size != row['bytes'] or info.st_mtime_ns != row['mtime_ns']:
                    raise ValueError('candidate changed after planning; cleanup stopped')
                log.write(json.dumps(dict(event='attempt', **row)) + '\n'); log.flush()
                f.unlink()
                log.write(json.dumps(dict(event='deleted', **row)) + '\n'); log.flush()
            log.write(json.dumps(dict(event='completed', bytes=report['bytes'])) + '\n')
            log.flush(); os.fsync(log.fileno())
        return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, default=DEFAULT_ROOT)
    parser.add_argument('--active', type=Path, required=True)
    parser.add_argument('--keep-recent', type=int, default=5)
    parser.add_argument('--pin', action='append', default=[])
    parser.add_argument('--apply', action='store_true')
    parser.add_argument('--manifest', type=Path)
    args = parser.parse_args()
    print(json.dumps(retain(args.root, args.active, apply=args.apply, manifest=args.manifest,
                            keep_recent=args.keep_recent, pins=args.pin), indent=2))
