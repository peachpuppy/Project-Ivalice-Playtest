"""Compile the game on a player's PC with the portable clang/MinGW toolchain (no Visual Studio,
CMake or Ninja). Standard library only, so the embedded Python in the playtest package can run it.

usage: build_game_portable.py --package DIR --upstream DIR --toolchain DIR --build DIR
                              [--plan release/build-plan-966.json] [--jobs N]

--package   the package folder written by build_from_rom.py (generated from YOUR game dump;
            it stays on this PC)
--upstream  the ndsrecomp source folder (only the files the plan names are read)
--toolchain the llvm-mingw folder (contains bin/clang.exe)
--build     a scratch folder for objects; the finished game is copied to PACKAGE/native-build-01/

The plan lists every compiler and linker step exported from the reviewed developer build
(tools/export_build_plan.py). Re-running skips objects whose command and inputs did not change.
Fresh installs publish the player and receipt together. On direct rebuilds the two renames
are separate. If interrupted between them, rerun before relying on the receipt.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from python_command import python_command  # noqa: E402

REPO = Path(__file__).resolve().parent.parent
DEFAULT_PLAN = REPO / 'release' / 'build-plan-966.json'
BELOW_NORMAL = 0x00004000 if os.name == 'nt' else 0


def say(*parts):
    print(time.strftime('%H:%M:%S'), *parts, flush=True)


ENV = dict(os.environ)


def run(argv, cwd=None):
    return subprocess.run(argv, cwd=cwd, capture_output=True, encoding='utf-8', errors='replace',
                          creationflags=BELOW_NORMAL, env=ENV)


def dependencies(text):
    """The files named after the first colon-space of a compiler dependency file (-MMD -MF)."""
    text = text.replace('\\\r\n', ' ').replace('\\\n', ' ')
    text = text.split(': ', 1)[1] if ': ' in text else ''
    names, name, i = [], '', 0
    while i < len(text):
        c = text[i]
        if c == '\\' and text[i + 1:i + 2] in (' ', '#'):  # an escaped space or hash belongs to the name
            name += text[i + 1]
            i += 1
        elif c == '$' and text[i + 1:i + 2] == '$':
            name += '$'
            i += 1
        elif c in ' \t\r\n':  # Unicode spaces are literal characters in a makefile path.
            if name:
                names.append(name)
            name = ''
            if c == '\n':
                break
        else:
            name += c
        i += 1
    return names + ([name] if name else [])


def file_hash(path, known):
    """SHA-256 of a file, read once per build; None when it is missing."""
    if path not in known:
        try:
            known[path] = hashlib.sha256(Path(path).read_bytes()).hexdigest()
        except OSError:
            known[path] = None
    return known[path]


def is_current(stamp, out, key, generated, known):
    """Can this object file be kept? Its command, its source and every header it included must be the same.
    Stamps written before headers were recorded hold the key alone. They are trusted only for the
    generated game code, which includes no header of this repository."""
    if not (out.is_file() and stamp.is_file()):
        return False
    text = stamp.read_text(encoding='utf-8')
    if text == key:
        return generated
    try:
        old = json.loads(text)
        files = old['files']
        if old['key'] != key or not files:
            return False
        # A missing or unreadable dependency has no digest. Two failed reads are not a match.
        return all(value is not None and file_hash(name, known) == value for name, value in files.items())
    except (ValueError, KeyError, TypeError, AttributeError):
        return False


def check_wide_columns(plan):
    """The 16:9 pages of this source read the DS's true columns. They need the staged geometry engine
    (tools/prepare_dev_soft3d_source.py); on the upstream one they would read one column off."""
    names = [job['src'] for job in plan['compile'] if job['src'].endswith('/GPU3D.cpp')]
    if (REPO / 'runtime' / 'dev_wide_clip.hpp').is_file() and any(name.startswith('{upstream}') for name in names):
        raise SystemExit('The build plan is older than the source: it compiles the upstream GPU3D.cpp, but '
                         'runtime/dev_wide_clip.hpp needs the staged one. Take tools/ and release/ from the '
                         'same version as runtime/.')


def player_hash(path):
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def existing_output(folder):
    """Reject links and Windows junctions before writing into an existing output directory."""
    try:
        info = folder.lstat()
    except FileNotFoundError:
        return False
    if not stat.S_ISDIR(info.st_mode) or getattr(info, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise SystemExit('Expected a direct output directory at ' + str(folder))
    return True


def install_player(exe, final, record, rebuilding):
    """Never let the launcher see a partial executable, even if the disk fills during the copy."""
    # Stage next to the destination so publishing is a rename, not another copy.
    with tempfile.TemporaryDirectory(dir=final.parent, prefix='.install-') as scratch:
        staged = Path(scratch) / 'ready'
        staged.mkdir()
        player = staged / exe.name
        receipt = staged / 'build-portable.json'
        shutil.copy2(exe, player)
        if player_hash(player) != record['executable_sha256']:
            raise OSError('The copied game program differs from the linked file.')
        receipt.write_text(json.dumps(record, indent=1) + '\n', encoding='utf-8')
        if existing_output(final) != rebuilding:
            raise SystemExit('The player output folder changed during the build. Check the folder before retrying.')
        if not rebuilding:
            staged.rename(final)  # Normal Setup publishes both files together.
        else:
            # A direct developer rebuild can already have a working player here.
            player.replace(final / player.name)
            try:
                receipt.replace(final / receipt.name)
            except OSError as exc:
                raise SystemExit('The rebuilt player was installed, but build-portable.json could not be '
                                 'updated. Rerun the build before relying on the receipt: ' + str(exc)) from exc


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--package', type=Path, required=True)
    ap.add_argument('--upstream', type=Path, required=True)
    ap.add_argument('--toolchain', type=Path, required=True)
    ap.add_argument('--build', type=Path, required=True)
    ap.add_argument('--plan', type=Path, default=DEFAULT_PLAN)
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 2)
    a = ap.parse_args(argv)
    plan_bytes = a.plan.read_bytes()
    plan = json.loads(plan_bytes.decode('utf-8'))
    if plan.get('format') != 1:
        raise SystemExit('unsupported build plan format')
    check_wide_columns(plan)
    package = a.package.resolve()
    final = package / 'native-build-01'
    rebuilding = existing_output(final)
    build = a.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    temp = build / 'tmp'  # the compiler and linker need a writable temp folder of their own
    temp.mkdir(exist_ok=True)
    ENV.update(TMP=str(temp), TEMP=str(temp))
    roots = {'repo': REPO, 'package': package, 'upstream': a.upstream.resolve(),
             'toolchain': a.toolchain.resolve(), 'build': build}

    def fill(text):
        for key, value in roots.items():
            text = text.replace('{' + key + '}', str(value).replace('\\', '/'))
        return text

    clang = Path(fill('{toolchain}/bin/clang.exe' if os.name == 'nt' else '{toolchain}/bin/clang'))
    if not clang.is_file():
        raise SystemExit('clang not found in the toolchain folder: ' + str(clang))
    started = time.time()
    say('staging renderer and sound sources')
    for step in plan['stage']:
        cmd = python_command(fill('{repo}/' + step[0]), *[fill(x) for x in step[1:]])
        r = run(cmd)
        if r.returncode:
            raise SystemExit('staging failed: %s\n%s%s' % (step[0], r.stdout[-2000:], r.stderr[-2000:]))

    # Biggest sources first: one generated file alone takes minutes, and starting it last left
    # every other thread idle at the end. The order does not change any object file.
    jobs = sorted(plan['compile'], key=lambda j: -Path(fill(j['src'])).stat().st_size)
    stamps = build / 'stamps'
    stamps.mkdir(exist_ok=True)
    known = {}

    def compile_one(job):
        argv = [fill(x) for x in job['argv']]
        out = Path(fill(job['out']))
        src = Path(fill(job['src']))
        key = hashlib.sha256(json.dumps(argv).encode() + src.read_bytes()).hexdigest()
        stamp = stamps / (hashlib.sha256(job['out'].encode()).hexdigest()[:24] + '.txt')
        generated = not any('{repo}' in x for x in job['argv'])
        if is_current(stamp, out, key, generated, known):
            return None
        out.parent.mkdir(parents=True, exist_ok=True)
        stamp.unlink(missing_ok=True)
        deps = stamp.with_suffix('.d')
        r = run(argv + ['-MMD', '-MF', str(deps)])  # the compiler lists the headers it read
        if r.returncode:
            return '%s\n%s%s' % (job['src'], r.stdout[-3000:], r.stderr[-3000:])
        files = {name: file_hash(name, known) for name in dependencies(deps.read_text(encoding='utf-8'))}
        stamp.write_text(json.dumps({'key': key, 'files': files}), encoding='utf-8')
        deps.unlink()
        return None

    say('compiling %d files with %d jobs (this is the long part)' % (len(jobs), a.jobs))
    done = 0
    # Progress is reported as files finish, with a share weighted by source size (the work is
    # roughly proportional to it), so a progress bar moves steadily instead of in jumps.
    sizes = {id(job): Path(fill(job['src'])).stat().st_size for job in jobs}
    total_bytes, done_bytes = max(1, sum(sizes.values())), 0
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        futures = {pool.submit(compile_one, job): job for job in jobs}
        for future in concurrent.futures.as_completed(futures):
            error = future.result()
            done += 1
            done_bytes += sizes[id(futures[future])]
            if error:
                for waiting in futures:
                    waiting.cancel()
                raise SystemExit('compile failed: ' + error)
            if done % 10 == 0 or done == len(jobs):
                say('compiled %d/%d (%d%%)' % (done, len(jobs), 100 * done_bytes // total_bytes))

    ar = fill('{toolchain}/bin/llvm-ar.exe' if os.name == 'nt' else '{toolchain}/bin/llvm-ar')
    ranlib = fill('{toolchain}/bin/llvm-ranlib.exe' if os.name == 'nt' else '{toolchain}/bin/llvm-ranlib')
    for lib in plan['archive']:
        out = Path(fill(lib['out']))
        if out.exists():
            out.unlink()
        for cmd in ([ar, 'qc', str(out)] + [fill(x) for x in lib['members']], [ranlib, str(out)]):
            r = run(cmd)
            if r.returncode:
                raise SystemExit('archive failed: %s\n%s%s' % (out.name, r.stdout, r.stderr))
    say('linking')
    rsp = build / 'link.rsp'
    rsp.write_text('\n'.join('"%s"' % fill(x) if ' ' in fill(x) else fill(x) for x in plan['link']['rsp']) + '\n',
                   encoding='utf-8')  # the linker reads it so in every folder
    link = [fill(x) for x in plan['link']['argv']]
    # Windows: give the program an icon and version details (Properties > Details) and leave
    # out the link timestamp. Blank, never-seen programs are more often flagged by mistake by
    # antivirus tools. Resources only: the game code and its behaviour are unchanged.
    rc = Path(fill('{repo}/tools/launcher/ivalice_launcher.rc'))
    if os.name == 'nt' and rc.is_file():
        if not (rc.parent / 'ivalice.ico').is_file():  # drawn here; no image file is kept in the repo
            run(python_command(rc.parent / 'make_icon.py'))
        res = build / 'ivalice_game.res'
        r = run([fill('{toolchain}/bin/windres.exe'), '-DIVALICE_GAME', str(rc), '-O', 'coff', '-o', str(res)],
                cwd=str(rc.parent))
        if r.returncode:
            raise SystemExit('resource step failed:\n' + r.stdout[-3000:] + r.stderr[-3000:])
        link[-2:-2] = [str(res), '-Wl,--no-insert-timestamp']
    r = run(link, cwd=str(build))
    if r.returncode:
        raise SystemExit('link failed:\n' + r.stdout[-3000:] + r.stderr[-3000:])
    exe = build / plan['target']
    record = {'status': 'BUILT_PORTABLE_NOT_RUN', 'toolchain': plan['toolchain'],
              'plan_sha256': hashlib.sha256(plan_bytes).hexdigest(),
              'executable_sha256': player_hash(exe),
              'seconds': round(time.time() - started)}
    install_player(exe, final, record, rebuilding)
    say('built', final / plan['target'], 'in', record['seconds'], 's')
    return 0


if __name__ == '__main__':
    sys.exit(main())
