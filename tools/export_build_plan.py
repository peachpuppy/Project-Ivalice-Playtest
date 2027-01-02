"""Developer tool: turn a working clang/MinGW CMake+Ninja build of the game into a portable build plan.

usage: export_build_plan.py --build B --repo R --package P --upstream U --toolchain T --out PLAN.json [--cpu0-parts N]
       export_build_plan.py --from-plan OLD.json [--cpu0-parts N] [--no-auto-import] [--add-bank BANK ...]
                            [--light-rows] --out PLAN.json   (rewrite an existing plan)

The plan is what tools/build_game_portable.py replays on a player's PC without CMake, Ninja or
Visual Studio. It holds only file names, compiler flags and placeholders ({repo}, {package},
{upstream}, {toolchain}, {build}); object files get neutral names so no local path is recorded.
No game code or bytes are included. Requires ninja (developer machine only).
"""
import argparse
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

TARGET = 'ivalice_dev_boot.exe'
STAGE = [  # configure-time staging done by cmake/DevBoot.cmake (execute_process)
    ['tools/prepare_dev_audio_source.py', '{upstream}', '{build}'],
    ['tools/prepare_dev_video_source.py', '{upstream}', '{build}'],
    ['tools/prepare_dev_soft3d_source.py', '{upstream}', '{build}'],
    ['tools/prepare_dev_row_header.py', '{upstream}', '{build}'],
]


def norm(p):
    return str(p).replace('\\', '/')


class Mapper:
    def __init__(self, roots):
        # longest first so nested roots (build inside package parent, etc.) map correctly
        self.roots = sorted(((norm(Path(v).resolve()), k) for k, v in roots.items()), key=lambda x: -len(x[0]))
        self.objects = {}

    def path(self, text):
        t = norm(text)
        low = t.lower()
        for root, key in self.roots:
            if low.startswith(root.lower() + '/') or low == root.lower():
                return '{' + key + '}' + t[len(root):]
        return t

    def obj(self, text):
        """Neutral, collision-free object name keyed by the CMake object path."""
        key = norm(text)
        if key not in self.objects:
            m = re.match(r'CMakeFiles/([^/]+)\.dir/(.*)$', key)
            target = m.group(1) if m else 'misc'
            base = Path(key).name
            name = 'obj/%s/%s' % (target, base)
            used = set(self.objects.values())
            n = 1
            while name in used:
                n += 1
                name = 'obj/%s/%d-%s' % (target, n, base)
            self.objects[key] = name
        return '{build}/' + self.objects[key]


def split_win(cmd):
    return shlex.split(cmd.replace('\\', '/'), posix=True)


BODY_SRC = '{package}/authored_cpu0.c'


def split_cpu0_jobs(plan, count):
    """Compile the ARM9 body as `count` parts (tools/split_cpu0_body.py) instead of one 172 MB file.

    Each part gets the body's exact compiler flags; only the source and object names change.
    The link takes the part objects, in part order, where the body object was."""
    import split_cpu0_body as S
    hits = [i for i, job in enumerate(plan['compile']) if job['src'] == BODY_SRC]
    if len(hits) != 1:
        raise SystemExit('expected exactly one compile step for ' + BODY_SRC)
    job = plan['compile'][hits[0]]
    old_out = job['out']
    if (not old_out.endswith('/authored_cpu0.c.obj') or job['argv'].count(old_out) != 1
            or job['argv'].count(BODY_SRC) != 1):
        raise SystemExit('unexpected compile step for ' + BODY_SRC)
    parts = []
    for name in S.part_names(count):
        src, out = '{package}/' + name, old_out[:-len('authored_cpu0.c.obj')] + name + '.obj'
        parts.append({'src': src, 'out': out,
                      'argv': [out if x == old_out else src if x == BODY_SRC else x for x in job['argv']]})
    plan['compile'][hits[0]:hits[0] + 1] = parts
    outs = [x['out'] for x in parts]

    def swap(items):
        n = items.count(old_out)
        if n:
            i = items.index(old_out)
            items[i:i + 1] = outs
        return n
    used = swap(plan['link']['rsp']) + sum(swap(lib['members']) for lib in plan['archive'])
    if used != 1:
        raise SystemExit('body object must be linked exactly once (found %d)' % used)
    return plan


NO_AUTO_IMPORT = '-fno-auto-import'


def add_no_auto_import(plan):
    """Every clang compile step gets -fno-auto-import (cmake/DevBoot.cmake adds it to MinGW clang
    builds, so a fresh ninja export already has it): globals of the executable are reached directly
    instead of through MinGW auto-import pointers. Steps that have it are left as they are."""
    n = 0
    for job in plan['compile']:
        a = job['argv']
        if a[0].endswith(('/clang.exe', '/clang++.exe')) and NO_AUTO_IMPORT not in a:
            a.insert(1, NO_AUTO_IMPORT)
            n += 1
    print('%s added to %d of %d compile steps' % (NO_AUTO_IMPORT, n, len(plan['compile'])))
    return plan


BANK_NAME = re.compile(r'copy_cpu([01])_\d+')


def add_bank(plan, bank):
    """Compile and link one more copied-code bank: the steps of the last copy bank of the same CPU, renamed.

    The new objects are linked straight after that bank's, the place profile.cmake gives them."""
    match = BANK_NAME.fullmatch(bank)
    if not match:
        raise SystemExit('not a copy bank name: ' + bank)
    suffixes = ('.c', '_dispatch.c', '_identity.c')
    srcs = [job['src'] for job in plan['compile']]
    if any('{package}/' + bank + s in srcs for s in suffixes):
        raise SystemExit('the plan already compiles ' + bank)
    last = [m[1] for m in (re.fullmatch(r'\{package\}/(copy_cpu%s_\d+)_identity\.c' % match[1], s) for s in srcs) if m][-1]
    at = [srcs.index('{package}/' + last + s) for s in suffixes]
    rsp = plan['link']['rsp']
    outs = [plan['compile'][i]['out'] for i in at]
    if at != list(range(at[0], at[0] + 3)) or outs[0] not in rsp or rsp[rsp.index(outs[0]):][:3] != outs:
        raise SystemExit('unexpected steps for ' + last)

    def rename(text):
        return re.sub(r'/%s(?=(?:_dispatch|_identity)?\.c)' % last, '/' + bank, text)
    new = [{'src': rename(job['src']), 'out': rename(job['out']), 'argv': [rename(x) for x in job['argv']]}
           for job in plan['compile'][at[0]:at[0] + 3]]
    plan['compile'][at[2] + 1:at[2] + 1] = new
    end = rsp.index(outs[2]) + 1
    rsp[end:end] = [job['out'] for job in new]
    return plan


# The files that hold one function for each instruction of the game. The regions, which run most of the time,
# are not among them and keep their full optimisation.
ROW_SOURCE = re.compile(r'\{package\}/(?:(?:copy|wram)_cpu[01]_[0-9]+|authored_cpu[01](?:_part_[0-9]{2})?)\.c')
ROW_OPTIONS = ['-O1', '-iquote', '{build}/dev-row-source']


def light_rows(plan):
    """Compile the single instructions with called helpers (tools/prepare_dev_row_header.py) and at -O1."""
    for job in plan['compile']:
        command = job['argv']
        if ROW_SOURCE.fullmatch(job['src']) and ROW_OPTIONS[1] not in command:
            at = command.index('-o')
            command[at:at] = ROW_OPTIONS
    plan['stage'] = STAGE
    return plan


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for k in ('build', 'repo', 'package', 'upstream', 'toolchain'):
        ap.add_argument('--' + k, type=Path)
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--ninja', default='ninja')
    ap.add_argument('--cpu0-parts', type=int, default=0,
                    help='compile authored_cpu0.c as this many parts (tools/split_cpu0_body.py); 0 = one file')
    ap.add_argument('--from-plan', type=Path,
                    help='rewrite this existing plan (--cpu0-parts, --no-auto-import) instead of reading a ninja build')
    ap.add_argument('--no-auto-import', action='store_true',
                    help='with --from-plan: add ' + NO_AUTO_IMPORT + ' to every clang compile step (see add_no_auto_import)')
    ap.add_argument('--add-bank', action='append', default=[], metavar='BANK',
                    help='with --from-plan: also compile and link this copied-code bank (see add_bank); repeatable')
    ap.add_argument('--light-rows', action='store_true',
                    help='with --from-plan: compile the single instructions the quick way (see light_rows)')
    a = ap.parse_args()
    if a.from_plan:
        plan = json.loads(a.from_plan.read_text(encoding='utf-8'))
        if plan.get('format') != 1:
            raise SystemExit('unsupported build plan format')
        if a.cpu0_parts:
            split_cpu0_jobs(plan, a.cpu0_parts)
        if a.no_auto_import:
            add_no_auto_import(plan)
        for bank in a.add_bank:
            add_bank(plan, bank)
        if a.light_rows:
            light_rows(plan)
        write_plan(plan, a.out)
        return
    missing = [k for k in ('build', 'repo', 'package', 'upstream', 'toolchain') if getattr(a, k) is None]
    if missing:
        raise SystemExit('reading a ninja build needs --' + ', --'.join(missing))
    build = a.build.resolve()
    mp = Mapper({'build': build, 'repo': a.repo, 'package': a.package, 'upstream': a.upstream,
                 'toolchain': a.toolchain})
    lines = subprocess.check_output([a.ninja, '-C', str(build), '-t', 'commands', 'ivalice_dev_boot'],
                                    text=True).splitlines()
    compiles, archives = [], []
    for line in lines:
        if ' -c ' in line and ('clang.exe' in line or 'clang++.exe' in line):
            argv = split_win(line)
            out = argv[argv.index('-o') + 1]
            src = argv[argv.index('-c') + 1]
            clean, skip = [], 0
            for i, x in enumerate(argv):
                if skip:
                    skip -= 1
                    continue
                if x in ('-MT', '-MF'):
                    skip = 1
                    continue
                if x in ('-MD',):
                    continue
                clean.append(x)
            res = []
            for i, x in enumerate(clean):
                if i == 0:
                    res.append('{toolchain}/bin/' + Path(x).name)
                elif clean[i - 1] == '-o':
                    res.append(mp.obj(x))
                elif x.startswith('-I'):
                    res.append('-I' + mp.path(x[2:]))
                elif x.startswith('SHELL:'):
                    res.extend(x[6:].split())
                else:
                    res.append(mp.path(x))
            compiles.append({'src': mp.path(src), 'out': mp.obj(out), 'argv': res})
        elif 'llvm-ar' in line:
            body = re.search(r'/C "(.*)"', line.replace('\\', '/')).group(1)
            for part in body.split(' && '):
                argv = shlex.split(part, posix=True)
                if argv and argv[0].endswith('llvm-ar.exe'):
                    archives.append({'out': '{build}/' + argv[2],
                                     'members': [mp.obj(x) for x in argv[3:]]})
        elif TARGET in line and 'clang++' in line:
            pass  # rebuilt from build.ninja below (its inputs live in a response file)
        elif line.strip():
            raise SystemExit('unrecognised build step: ' + line[:200])
    # link edge from build.ninja
    text = (build / 'build.ninja').read_text(encoding='utf-8')
    m = re.search(r'^build ' + re.escape(TARGET) + r': (\S+) (.*?)$\n((?:  .*\n)+)', text, re.M)
    if not m:
        raise SystemExit('link edge not found')
    inputs = m.group(2).split(' | ')[0].split(' || ')[0].split()
    vars_ = dict(re.findall(r'^  (\w+) = (.*)$', m.group(3), re.M))
    link = ['{toolchain}/bin/clang++.exe'] + vars_.get('FLAGS', '').split() + vars_.get('LINK_FLAGS', '').split()
    rsp = [mp.obj(x) if x.startswith('CMakeFiles/') else ('{build}/' + x if x.endswith('.a') else x)
           for x in inputs]
    rsp += vars_.get('LINK_PATH', '').split()
    rsp += ['{build}/' + x if x.endswith('.a') else x for x in vars_.get('LINK_LIBRARIES', '').split()]
    link += ['@{build}/link.rsp', '-o', '{build}/' + TARGET]
    plan = {
        'format': 1,
        'target': TARGET,
        'toolchain': 'llvm-mingw-20261117-ucrt-x86_64',
        'stage': STAGE,
        'compile': compiles,
        'archive': archives,
        'link': {'argv': link, 'rsp': rsp},
    }
    if a.cpu0_parts:
        split_cpu0_jobs(plan, a.cpu0_parts)
    write_plan(plan, a.out)


def write_plan(plan, out):
    blob = json.dumps(plan, indent=1, sort_keys=False)
    # any absolute path (drive letter, user or home folder) means a root was not mapped
    hit = re.search(r'[A-Za-z]:/|/Users/|/home/', blob)
    if hit:
        raise SystemExit('plan still contains a local path near: ' + blob[max(0, hit.start() - 80):hit.start() + 80])
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(blob + '\n')
    print('compile steps', len(plan['compile']), 'archives', len(plan['archive']), 'link inputs', len(plan['link']['rsp']))


if __name__ == '__main__':
    main()
