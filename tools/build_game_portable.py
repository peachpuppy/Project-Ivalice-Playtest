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
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

REPO = Path(__file__).resolve().parent.parent
DEFAULT_PLAN = REPO / 'release' / 'build-plan-966.json'
BELOW_NORMAL = 0x00004000 if os.name == 'nt' else 0


def say(*parts):
    print(time.strftime('%H:%M:%S'), *parts, flush=True)


ENV = dict(os.environ)


def run(argv, cwd=None):
    return subprocess.run(argv, cwd=cwd, capture_output=True, text=True, creationflags=BELOW_NORMAL, env=ENV)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--package', type=Path, required=True)
    ap.add_argument('--upstream', type=Path, required=True)
    ap.add_argument('--toolchain', type=Path, required=True)
    ap.add_argument('--build', type=Path, required=True)
    ap.add_argument('--plan', type=Path, default=DEFAULT_PLAN)
    ap.add_argument('--jobs', type=int, default=os.cpu_count() or 2)
    a = ap.parse_args(argv)
    plan = json.loads(a.plan.read_text(encoding='utf-8'))
    if plan.get('format') != 1:
        raise SystemExit('unsupported build plan format')
    build = a.build.resolve()
    build.mkdir(parents=True, exist_ok=True)
    temp = build / 'tmp'  # the compiler and linker need a writable temp folder of their own
    temp.mkdir(exist_ok=True)
    ENV.update(TMP=str(temp), TEMP=str(temp))
    roots = {'repo': REPO, 'package': a.package.resolve(), 'upstream': a.upstream.resolve(),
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
        cmd = [sys.executable, '-B', fill('{repo}/' + step[0])] + [fill(x) for x in step[1:]]
        r = run(cmd)
        if r.returncode:
            raise SystemExit('staging failed: %s\n%s%s' % (step[0], r.stdout[-2000:], r.stderr[-2000:]))

    # Biggest sources first: one generated file alone takes minutes, and starting it last left
    # every other thread idle at the end. The order does not change any object file.
    jobs = sorted(plan['compile'], key=lambda j: -Path(fill(j['src'])).stat().st_size)
    stamps = build / 'stamps'
    stamps.mkdir(exist_ok=True)

    def compile_one(job):
        argv = [fill(x) for x in job['argv']]
        out = Path(fill(job['out']))
        src = Path(fill(job['src']))
        key = hashlib.sha256(json.dumps(argv).encode() + src.read_bytes()).hexdigest()
        stamp = stamps / (hashlib.sha256(job['out'].encode()).hexdigest()[:24] + '.txt')
        if out.is_file() and stamp.is_file() and stamp.read_text() == key:
            return None
        out.parent.mkdir(parents=True, exist_ok=True)
        r = run(argv)
        if r.returncode:
            return '%s\n%s%s' % (job['src'], r.stdout[-3000:], r.stderr[-3000:])
        stamp.write_text(key)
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
                pool.shutdown(cancel_futures=True)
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
    rsp.write_text('\n'.join('"%s"' % fill(x) if ' ' in fill(x) else fill(x) for x in plan['link']['rsp']) + '\n')
    link = [fill(x) for x in plan['link']['argv']]
    # Windows: give the program an icon and version details (Properties > Details) and leave
    # out the link timestamp. Blank, never-seen programs are more often flagged by mistake by
    # antivirus tools. Resources only: the game code and its behaviour are unchanged.
    rc = Path(fill('{repo}/tools/launcher/ivalice_launcher.rc'))
    if os.name == 'nt' and rc.is_file():
        if not (rc.parent / 'ivalice.ico').is_file():  # drawn here; no image file is kept in the repo
            run([sys.executable, '-B', str(rc.parent / 'make_icon.py')])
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
    final = a.package.resolve() / 'native-build-01'
    final.mkdir(exist_ok=True)
    shutil.copy2(exe, final / plan['target'])
    record = {'status': 'BUILT_PORTABLE_NOT_RUN', 'toolchain': plan['toolchain'],
              'plan_sha256': hashlib.sha256(a.plan.read_bytes()).hexdigest(),
              'executable_sha256': hashlib.sha256(exe.read_bytes()).hexdigest(),
              'seconds': round(time.time() - started)}
    (final / 'build-portable.json').write_text(json.dumps(record, indent=1) + '\n')
    say('built', final / plan['target'], 'in', record['seconds'], 's')
    return 0


if __name__ == '__main__':
    sys.exit(main())
