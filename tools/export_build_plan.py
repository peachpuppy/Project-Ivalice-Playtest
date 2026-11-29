"""Developer tool: turn a working clang/MinGW CMake+Ninja build of the game into a portable build plan.

usage: export_build_plan.py --build B --repo R --package P --upstream U --toolchain T --out PLAN.json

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

TARGET = 'ivalice_dev_boot.exe'
STAGE = [  # configure-time staging done by cmake/DevBoot.cmake (execute_process)
    ['tools/prepare_dev_audio_source.py', '{upstream}', '{build}'],
    ['tools/prepare_dev_video_source.py', '{upstream}', '{build}'],
    ['tools/prepare_dev_soft3d_source.py', '{upstream}', '{build}'],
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


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for k in ('build', 'repo', 'package', 'upstream', 'toolchain', 'out'):
        ap.add_argument('--' + k, type=Path, required=True)
    ap.add_argument('--ninja', default='ninja')
    a = ap.parse_args()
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
    blob = json.dumps(plan, indent=1, sort_keys=False)
    # any absolute path (drive letter, user or home folder) means a root was not mapped
    hit = re.search(r'[A-Za-z]:/|/Users/|/home/', blob)
    if hit:
        raise SystemExit('plan still contains a local path near: ' + blob[max(0, hit.start() - 80):hit.start() + 80])
    with open(a.out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(blob + '\n')
    print('compile steps', len(compiles), 'archives', len(archives), 'link inputs', len(rsp))


if __name__ == '__main__':
    main()
