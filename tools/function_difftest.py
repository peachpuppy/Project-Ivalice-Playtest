"""Function-level differential tests: translated native code vs an independent
reference interpreter (tools/difftest/armref.c).

Two modes:
  synthetic  authored payloads only (tools/difftest/synthetic_suite.py). Runs
             the pinned translator on them in two entry layouts and compares.
             Safe for the public repository; writes only to --out.
  private    real game functions. Reads a private package (image + entry list
             + generated bank) and writes everything under --out, which must be
             outside the repository. Nothing private is printed except
             addresses, counts and register values of failing cases.

Plain-language summary: for each function and each seeded input we run the
same guest machine code twice, once through the translator's C and once
through our own interpreter, and check that registers, flags, every memory
read/write, every stubbed call and the instruction count all match.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import ivalice_paths

HERE = Path(__file__).resolve().parent
REPO = HERE.parent
DIFFTEST = HERE / 'difftest'
sys.path.insert(0, str(DIFFTEST))

UPSTREAM_COMMIT = '54967a4e'
DEFAULT_SOURCE = ivalice_paths.NDSRECOMP
DEFAULT_VCVARS = Path('C:/Program Files/Microsoft Visual Studio/18/Community/VC/Auxiliary/Build/vcvars64.bat')
PAUSE_FILE = ivalice_paths.PAUSE_FILE
HOST_SOURCES = ['armref.c', 'difftest_sandbox.c', 'difftest_native_host.c', 'difftest_main.c']
AFFINITY_HEX = 'F0000F'   # CPUs 0-3 and 20-23; 4-19 are reserved for timing runs


def require_not_paused():
    if PAUSE_FILE.exists():
        raise SystemExit('Maple mode: PAUSED.txt exists; nothing is launched.')


def inside(path, parent):
    try:
        Path(path).resolve().relative_to(Path(parent).resolve())
        return True
    except ValueError:
        return False


def abi_globals(header):
    """Definitions for every data object the ABI header declares extern."""
    out = {}
    for match in re.finditer(r'^extern\s+([^;\n]+);', header, re.M):
        decl = match[1].strip()
        if '(' in decl or decl.startswith('"'):
            continue
        name = re.search(r'(\w+)\s*(?:\[[^]]*\])?$', decl)
        if not name or name[1] == 'g_nds_active':
            continue
        out[name[1]] = decl + ' = {0};'
    if 'g_cpu' not in out:
        raise RuntimeError('Unrecognized ABI header')
    return '\n'.join(out.values()) + '\n'


def check_translator(source):
    head = subprocess.run(['git', '--git-dir=' + str(source / '.git'), 'rev-parse', 'HEAD'],
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True).stdout.decode().strip()
    if not head.startswith(UPSTREAM_COMMIT):
        raise RuntimeError('Translator checkout is not the pinned revision ' + UPSTREAM_COMMIT)
    exe = source / 'recompiler' / 'build-ivalice' / ('nds_recompile.exe' if os.name == 'nt' else 'nds_recompile')
    if not exe.is_file():
        raise RuntimeError('Existing translator build not found: ' + str(exe))
    return exe


def write_fragment_config(path, bank, base, image, entries):
    import hashlib
    lines = ['[program]', 'name="difftest"', 'id="{}"'.format(bank), 'cpu="arm9"',
             'load_address={}'.format(base), 'size={}'.format(len(image)), 'entry_pc={}'.format(entries[0][0]),
             'authoritative_entry_points=true', '[identity]', 'sha1="{}"'.format(hashlib.sha1(image).hexdigest())]
    for addr, thumb, size in entries:
        lines += ['[[entry_point]]', 'addr={}'.format(addr), 'mode="{}"'.format('thumb' if thumb else 'arm'),
                  'name="dt_{:x}_{}"'.format(addr, 'thumb' if thumb else 'arm'), 'size={}'.format(size)]
    path.write_text('\n'.join(lines) + '\n')


def translate(exe, work, bank, base, image, entries):
    work.mkdir(parents=True, exist_ok=True)
    (work / 'fragment.bin').write_bytes(image)
    write_fragment_config(work / 'fragment.toml', bank, base, image, entries)
    env = os.environ.copy()
    env['NDSRECOMP_NO_RELOC_SCAN'] = '1'
    with (work / 'translation.log').open('wb') as log:
        result = subprocess.run([str(exe), '--config', str(work / 'fragment.toml'), '--bin', str(work / 'fragment.bin'),
                                 '--out', str(work), '--bank', bank, '--validate-live-bytes',
                                 '--inline-leaf-max-insns', '0'], cwd=str(work), env=env, stdout=log,
                                stderr=subprocess.STDOUT, timeout=600)
    if result.returncode:
        raise RuntimeError('Translator failed; see ' + str(work / 'translation.log'))
    return [bank + '.c', bank + '_dispatch.c'], ['g_dispatch_' + bank]


def write_config(work, functions, dispatch_symbols, headers):
    lines = ['#ifndef DIFFTEST_CONFIG_H', '#define DIFFTEST_CONFIG_H', '#include "difftest.h"']
    lines += ['#include "runtime_arm.h"']
    for sym in dispatch_symbols:
        lines += ['extern const NdsDispatchEntry {}[];'.format(sym), 'extern const unsigned {}_len;'.format(sym)]
    lines += ['static const NdsDispatchEntry* const DT_DISPATCH_TABLES[] = {%s};' % ', '.join(dispatch_symbols),
              'static const unsigned* const DT_DISPATCH_LENS[] = {%s};' % ', '.join('&' + s + '_len' for s in dispatch_symbols),
              '#define DT_DISPATCH_TABLE_COUNT %du' % len(dispatch_symbols),
              'static const DtFunction DT_FUNCTIONS[] = {']
    for start, end, thumb, name in functions:
        lines.append('    {0x%08Xu, 0x%08Xu, %du, "%s"},' % (start, end, int(thumb), name))
    lines += ['};', '#define DT_FUNCTION_COUNT %du' % len(functions), '#endif', '']
    (work / 'difftest_config.h').write_text('\n'.join(lines))


def compile_harness(work, source, bank_sources, vcvars, exe_name='difftest.exe', cc=None, static_cpu=0):
    """Builds the harness executable in `work` with the bank sources already there.

    Bank sources are compiled with NDS_STATIC_CPU=static_cpu (0 ARM9, 1 ARM7),
    as the game build compiles each CPU's banks; the host files use 0."""
    for name in HOST_SOURCES + ['armref.h', 'difftest.h']:
        shutil.copyfile(str(DIFFTEST / name), str(work / name))
    header = (source / 'recompiler' / 'armv4t' / 'runtime_arm.h').read_text(encoding='utf-8')
    (work / 'abi_globals.inc').write_text(abi_globals(header))
    inc = [source / 'recompiler' / 'armv4t', source / 'external' / 'arm-recomp-core' / 'common']
    banks = list(bank_sources)
    if cc:
        prefix = ['taskset', '-c', '0-3,20-23', 'nice', '-n', '10'] if os.name != 'nt' else []
        flags = ['-O2', '-std=c11', '-w'] + ['-I' + str(p) for p in inc] + ['-I.']
        with (work / 'build.log').open('wb') as log:
            ok = subprocess.run(prefix + [cc, '-c', '-DNDS_STATIC_CPU=%d' % static_cpu] + flags + banks, cwd=str(work),
                                stdout=log, stderr=subprocess.STDOUT).returncode == 0
            objs = [Path(b).with_suffix('.o').name for b in banks]
            ok = ok and subprocess.run(prefix + [cc, '-DNDS_STATIC_CPU=0'] + flags + HOST_SOURCES + objs +
                                       ['-o', exe_name], cwd=str(work), stdout=log,
                                       stderr=subprocess.STDOUT).returncode == 0
    else:
        for path in (work, vcvars) + tuple(inc):
            if any(c in str(path) for c in '"%\r\n!&|<>^'):
                raise RuntimeError('Unsupported build path character')
        includes = ' '.join('/I"{}"'.format(p) for p in inc)
        objs = [Path(b).with_suffix('.obj').name for b in banks]
        # No /TC: it would make cl treat the .obj inputs of the link step as C source; .c files compile as C anyway.
        common = 'cl /nologo /std:c11 /O2 /W1 /MP4 {} /I.'.format(includes)
        batch = ['@echo off', 'call "{}" > vcvars.log 2>&1'.format(vcvars), 'if errorlevel 1 exit /b 1',
                 'start "" /B /WAIT /BELOWNORMAL /AFFINITY {} {} /c /DNDS_STATIC_CPU={} {} > build-banks.log 2>&1'.format(
                     AFFINITY_HEX, common, static_cpu, ' '.join(banks)),
                 'start "" /B /WAIT /BELOWNORMAL /AFFINITY {} {} /DNDS_STATIC_CPU=0 {} {} /Fe{} /link /MACHINE:X64 '
                 '/STACK:16777216 > build.log 2>&1'.format(AFFINITY_HEX, common, ' '.join(HOST_SOURCES), ' '.join(objs),
                                                          exe_name),
                 'if not exist {} exit /b 1'.format(exe_name), 'exit /b 0']
        (work / 'build.cmd').write_text('\r\n'.join(batch) + '\r\n')
        ok = subprocess.run([os.environ.get('COMSPEC', 'cmd.exe'), '/d', '/c', str(work / 'build.cmd')],
                            cwd=str(work)).returncode == 0
    if not ok or not (work / exe_name).exists():
        raise RuntimeError('Harness build failed; see ' + str(work / 'build.log'))
    return work / exe_name


def launch(exe, args, out_path, cwd):
    """Starts one harness process on the allowed CPUs at below-normal priority."""
    require_not_paused()
    out = open(str(out_path), 'wb')
    if os.name == 'nt':
        line = 'start "" /B /WAIT /BELOWNORMAL /AFFINITY {} "{}" {}'.format(AFFINITY_HEX, exe, ' '.join(args))
        # A plain string reaches cmd.exe verbatim; a list would escape the quotes.
        proc = subprocess.Popen('"{}" /d /c {}'.format(os.environ.get('COMSPEC', 'cmd.exe'), line), cwd=str(cwd),
                                stdout=out, stderr=subprocess.STDOUT)
    else:
        proc = subprocess.Popen(['taskset', '-c', '0-3,20-23', 'nice', '-n', '10', str(exe)] + args, cwd=str(cwd),
                                stdout=out, stderr=subprocess.STDOUT)
    proc._dt_out = out
    return proc


def read_results(path):
    rows, summary = [], None
    for line in Path(path).read_text().splitlines():
        line = line.strip()
        if not line.startswith('{'):
            continue
        row = json.loads(line)
        if row.get('summary'):
            summary = row
        else:
            rows.append(row)
    return rows, summary


def run_shards(exe, work, image_path, base, function_count, cases, shards, extra, tag=''):
    require_not_paused()
    shards = max(1, min(shards, 4, function_count))
    per = (function_count + shards - 1) // shards
    procs = []
    for k in range(shards):
        args = [str(image_path), '%X' % base, '--cases', str(cases), '--first', str(k * per), '--count', str(per)] + extra
        procs.append(launch(exe, args, work / ('results%s-%d.jsonl' % (tag, k)), work))
    for p in procs:
        p.wait()
        p._dt_out.close()
    rows = []
    for k in range(shards):
        rows += read_results(work / ('results%s-%d.jsonl' % (tag, k)))[0]
    return rows


def rules_of(args):
    if getattr(args, 'region', 'resident') == 'arm7':
        return ['armv4']  # ARMv4T: the ARMv4 result is the hardware's
    return ['arm946', 'armv4'] if args.unaligned_rule == 'both' else [args.unaligned_rule]


def run_rules(args, exe, work, image_path, base, count, extra):
    rows = []
    for rule in rules_of(args):
        rows += run_shards(exe, work, image_path, base, count, args.cases, args.jobs,
                           extra + ['--unaligned-rule', rule], '-' + rule)
    return rows


def tally_by_rule(rows):
    return {rule: tally([r for r in rows if r.get('halfword_rule') == rule])
            for rule in sorted({r.get('halfword_rule') for r in rows})}


def tally(rows):
    t = {'function_runs': len(rows), 'all_agree': 0, 'with_disagreement': 0, 'not_comparable': 0,
         'with_unaligned_disagreement': 0, 'with_native_gap': 0,
         'cases_agree': 0, 'cases_disagree': 0, 'cases_not_comparable': 0, 'cases_unaligned_agree': 0,
         'cases_unaligned_disagree': 0, 'cases_native_gap': 0}
    for r in rows:
        t['cases_agree'] += r['agree']
        t['cases_disagree'] += r['disagree']
        t['cases_not_comparable'] += r['not_comparable']
        t['cases_unaligned_agree'] += r['unaligned_agree']
        t['cases_unaligned_disagree'] += r['unaligned_disagree']
        t['cases_native_gap'] += r['native_gap']
        t['with_unaligned_disagreement'] += int(r['unaligned_disagree'] > 0)
        t['with_native_gap'] += int(r['native_gap'] > 0)
        if r['disagree']:
            t['with_disagreement'] += 1
        elif r['agree']:
            t['all_agree'] += 1
        else:
            t['not_comparable'] += 1
    return t


# ---- synthetic -------------------------------------------------------------

def layout_entries(functions, layout, image, base):
    entries = []
    for start, end, thumb, name in functions:
        if layout == 'whole':
            entries.append((start, thumb, end - start))
        else:
            step = 2 if thumb else 4
            entries += [(a, thumb, step) for a in range(start, end, step)]
    return sorted(entries)


def synthetic(args):
    from synthetic_suite import build_suite
    source = args.source.resolve()
    exe = check_translator(source)
    out = args.out.resolve()
    if inside(out, REPO):
        raise RuntimeError('Use an output folder outside the repository')
    out.mkdir(parents=True, exist_ok=True)
    image, base, functions = build_suite(random_blocks=args.random_blocks)
    (out / 'payload.bin').write_bytes(image)
    report = {'mode': 'synthetic', 'functions': len(functions), 'cases_per_function': args.cases, 'layouts': {}}
    for layout in ('insn', 'whole'):
        work = out / layout
        if work.exists():
            shutil.rmtree(str(work))
        bank = 'dt_' + layout
        bank_sources, symbols = translate(exe, work, bank, base, image, layout_entries(functions, layout, image, base))
        write_config(work, functions, symbols, [])
        harness = compile_harness(work, source, bank_sources, args.vcvars, cc=args.cc)
        rows = run_rules(args, harness, work, out / 'payload.bin', base, len(functions),
                         ['--mode', 'both', '--seed', str(args.seed)])
        report['layouts'][layout] = {'tally': tally(rows), 'by_rule': tally_by_rule(rows),
                                     'disagreements': [r for r in rows if r['disagree'] or r['unaligned_disagree']],
                                     'not_comparable': [r for r in rows if r['not_comparable']]}
        (work / 'rows.json').write_text(json.dumps(rows, indent=1))
    (out / 'report.json').write_text(json.dumps(report, indent=1))
    for layout, data in report['layouts'].items():
        for rule, t in data['by_rule'].items():
            print(layout, rule, json.dumps(t))
        for r in data['disagreements']:
            print('  DISAGREE', r['name'], r['mode'], json.dumps(r['disagreements'][0]))
    return report


# ---- private ---------------------------------------------------------------

BODY = re.compile(r'^void (\w+)\(void\) \{$')


def extract_bodies(package, wanted, work, parts=4):
    """Copies the generated bodies for `wanted` {(addr, thumb): (bank, function)} out of
    the private banks into `parts` C files plus one dispatch file."""
    by_bank = {}
    for key, (bank, fn) in wanted.items():
        by_bank.setdefault(bank, set()).add(fn)
    files = [open(str(work / ('dt_extract_%d.c' % k)), 'w', encoding='utf-8') for k in range(parts)]
    for f in files:
        f.write('#include "runtime_arm.h"\n')
    found, count = set(), 0
    for bank, names in sorted(by_bank.items()):
        with open(str(package / (bank + '.c')), 'r', encoding='utf-8') as src:
            body = None
            for line in src:
                if body is None:
                    m = BODY.match(line.rstrip('\n'))
                    if m and m[1] in names and m[1] not in found:
                        body, name = [line], m[1]
                else:
                    body.append(line)
                    if line.rstrip('\n') == '}':
                        files[count % parts].write(''.join(body) + '\n')
                        found.add(name)
                        count += 1
                        body = None
    for f in files:
        f.close()
    rows = sorted((addr, thumb, fn) for (addr, thumb), (bank, fn) in wanted.items() if fn in found)
    with open(str(work / 'dt_extract_dispatch.c'), 'w', encoding='utf-8') as out:
        out.write('#include "runtime_arm.h"\n')
        for fn in sorted({r[2] for r in rows}):
            out.write('void %s(void);\n' % fn)
        out.write('const NdsDispatchEntry g_dispatch_dt_extract[] = {\n')
        for addr, thumb, fn in rows:
            out.write('    {0x%08Xu, %du, %s, 0},\n' % (addr, int(thumb), fn))
        if not rows:
            out.write('    {0u, 0u, 0, 0},\n')
        out.write('};\nconst unsigned g_dispatch_dt_extract_len = %du;\n' % len(rows))
    return ({k for k, (bank, fn) in wanted.items() if fn in found},
            ['dt_extract_%d.c' % k for k in range(parts)] + ['dt_extract_dispatch.c'])


def _count(rows, key):
    out = {}
    for r in rows:
        out[r[key]] = out.get(r[key], 0) + 1
    return out


def region_inputs(package, region, rom):
    """Primary image, extra read-only segments, entry map, discovered functions and CPU for a region.

    resident   ARM9 resident image at 0x02000000
    overlay:N  ARM9 overlay N from the owned ROM (resident image as an extra segment)
    arm7       ARM7 load image and every copied ARM7 chunk (WRAM and main-RAM copies)
    """
    import guest_functions
    import function_inventory as inv
    image0 = (package / 'image0.bin').read_bytes()
    if region == 'resident':
        entries = guest_functions.resident_entries(package, len(image0))
        found = guest_functions.discover(image0, 0x02000000, entries)
        for f in found:
            f['_image'] = (image0, 0x02000000)
        return dict(primary=(0x02000000, image0), segments=[], entries=entries, found=found, cpu=0, arch='v5te')
    if region.startswith('overlay:'):
        number = int(region.split(':')[1])
        prep = json.loads((package / 'preparation.json').read_text())
        banks = [e['id'] for e in prep.get('extra_banks', []) if e.get('overlay_id') == number and e['cpu'] == 0]
        overlay = [o for o in inv.read_rom_overlays(rom) if o['id'] == number][0]
        if overlay['data'] is None:
            raise RuntimeError('compressed overlay')
        entries = inv.entries_of(package, banks)
        found = guest_functions.discover(overlay['data'], overlay['base'], entries)
        for f in found:
            f['_image'] = (overlay['data'], overlay['base'])
        return dict(primary=(overlay['base'], overlay['data']), segments=[(0x02000000, image0)], entries=entries,
                    found=found, cpu=0, arch='v5te')
    if region == 'arm7':
        image1 = (package / 'image1.bin').read_bytes()
        base1 = guest_functions.bank_header(package / 'cpu1.toml')[0]
        banks = ['authored_cpu1'] + [p.stem for p in sorted(package.glob('copy_cpu1_*.toml'))] + \
            [p.stem for p in sorted(package.glob('wram_cpu1_*.toml'))]
        entries = inv.entries_of(package, banks)
        chunks = [(base1, image1)]
        for bank in banks[1:]:
            load = guest_functions.bank_header(package / (bank + '.toml'))[0]
            chunks.append((load, (package / (bank + '.bin')).read_bytes()))
        found, seen = [], set()
        for base, data in chunks:
            for f in guest_functions.discover(data, base, entries):
                key = (f['start'], f['thumb'])
                if key in seen:
                    continue
                seen.add(key)
                f['_image'] = (data, base)
                found.append(f)
        return dict(primary=(base1, image1), segments=chunks[1:], entries=entries, found=found, cpu=1, arch='v4t')
    raise RuntimeError('unknown region ' + region)


def load_tested(paths):
    tested = set()
    for path in paths:
        for row in json.loads(Path(path).read_text()):
            tested.add(int(row['function'], 16))
    return tested


def private(args):
    import guest_functions
    package = args.package.resolve()
    out = args.out.resolve()
    if inside(out, REPO) or not inside(out, args.private_root):
        raise RuntimeError('Private output must be inside the private root and outside the repository')
    source = args.source.resolve()
    check_translator(source)
    out.mkdir(parents=True, exist_ok=True)
    r = region_inputs(package, args.region, args.rom)
    entries, found = r['entries'], r['found']
    pool = [f for f in found if f['start'] not in load_tested(args.exclude_rows)]
    chosen = guest_functions.select(pool, args.select, args.limit, extra=args.address)
    if args.part:
        k, n = (int(v) for v in args.part.split('/'))
        chosen = chosen[k - 1::n]
    (out / 'selection.json').write_text(json.dumps([{k: v for k, v in dict(f, instructions=len(f['instructions'])).items()
                                                     if not k.startswith('_')} for f in chosen], indent=1))
    # Follow shared tails and branches into other functions' code, so that every
    # instruction the function can execute has its generated body in the build.
    starts = {(f['start'], f['thumb']) for f in found}
    wanted = {}
    for f in chosen:
        data, base = f['_image']
        halves, end, untranslated = guest_functions.executed_extent(data, base, entries, f, starts)
        f['end'] = max(f['end'], end)
        for a in halves:
            if (a, f['thumb']) in entries:
                wanted[(a, f['thumb'])] = entries[(a, f['thumb'])]
    work = out / 'build'
    if work.exists():
        shutil.rmtree(str(work))
    work.mkdir()
    got, bank_sources = extract_bodies(package, wanted, work, parts=8)
    missing = set(wanted) - got
    functions = [(f['start'], f['end'], f['thumb'], 'f_%08x' % f['start']) for f in chosen]
    write_config(work, functions, ['g_dispatch_dt_extract'], [])
    harness = compile_harness(work, source, bank_sources, args.vcvars, cc=args.cc, static_cpu=r['cpu'])
    base, primary = r['primary']
    (work / 'image-primary.bin').write_bytes(primary)
    lines = []
    for k, (seg_base, data) in enumerate(r['segments']):
        name = work / ('segment-%02d.bin' % k)
        name.write_bytes(data)
        lines.append('%08X %s' % (seg_base, name))
    (work / 'segments.txt').write_text('\n'.join(lines) + '\n')
    extra = ['--mode', args.mode, '--seed', str(args.seed), '--steps', str(args.steps), '--arch', r['arch'],
             '--segments', str(work / 'segments.txt')]
    rows = run_rules(args, harness, work, work / 'image-primary.bin', base, len(functions), extra)
    report = {'mode': 'private', 'package': package.name, 'region': args.region, 'arch': r['arch'],
              'selection': args.select, 'part': args.part, 'excluded_already_tested': len(found) - len(pool),
              'functions': len(functions), 'discovered': len(found), 'discovered_by_class': _count(found, 'class'),
              'cases_per_function': args.cases, 'missing_entries': len(missing), 'tally': tally(rows),
              'by_rule': tally_by_rule(rows),
              'disagreements': [r for r in rows if r['disagree']],
              'unaligned_disagreements': [r for r in rows if r['unaligned_disagree']],
              'native_gaps': [r for r in rows if r['native_gap']],
              'not_comparable_reasons': {}}
    for row in rows:
        if row['not_comparable']:
            key = row['not_comparable_example'].split(':')[0] + ':' + row['not_comparable_example'].split(':')[-1]
            report['not_comparable_reasons'][key] = report['not_comparable_reasons'].get(key, 0) + 1
    (out / 'rows.json').write_text(json.dumps(rows, indent=1))
    (out / 'report.json').write_text(json.dumps(report, indent=1))
    for rule, t in report['by_rule'].items():
        print(rule, json.dumps(t))
    print('functions:', len(functions), 'missing generated entries:', len(missing))
    for row in report['disagreements']:
        print('DISAGREE', row['function'], row['mode'], json.dumps(row['disagreements'][0]))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    for name in ('synthetic', 'private'):
        p = sub.add_parser(name)
        p.add_argument('--source', type=Path, default=DEFAULT_SOURCE)
        p.add_argument('--vcvars', type=Path, default=DEFAULT_VCVARS)
        p.add_argument('--cc', help='use a gcc/clang-style compiler instead of MSVC (Linux)')
        p.add_argument('--out', type=Path, required=True)
        p.add_argument('--cases', type=int, default=64)
        p.add_argument('--seed', type=int, default=1)
        p.add_argument('--jobs', type=int, default=4)
        p.add_argument('--unaligned-rule', default='both', choices=['arm946', 'armv4', 'both'],
                       help='misaligned LDRH/LDRSH rule for the reference: DS ARM9 (arm946), the '
                            "translator's ARMv4 choice (armv4), or one run of each")
    s = sub.choices['synthetic']
    s.add_argument('--random-blocks', type=int, default=24)
    p = sub.choices['private']
    p.add_argument('--package', type=Path, required=True)
    p.add_argument('--private-root', type=Path, default=ivalice_paths.PRIVATE_HOME)
    p.add_argument('--select', default='leaf', choices=['leaf', 'calls', 'indirect', 'all', 'any'])
    p.add_argument('--limit', type=int, default=200)
    p.add_argument('--address', type=lambda v: int(v, 0), action='append', default=[])
    p.add_argument('--mode', default='unwind', choices=['unwind', 'inline', 'both'])
    p.add_argument('--steps', type=int, default=200000)
    p.add_argument('--region', default='resident', help='resident, overlay:N or arm7')
    p.add_argument('--rom', type=Path, default=ivalice_paths.ROM)
    p.add_argument('--exclude-rows', type=Path, action='append', default=[],
                   help='rows.json of earlier runs; functions already tested there are skipped')
    p.add_argument('--part', help='K/N: run every N-th selected function starting at K (split big batches)')
    args = parser.parse_args()
    require_not_paused()
    report = synthetic(args) if args.command == 'synthetic' else private(args)
    t = report['layouts']['insn']['tally'] if args.command == 'synthetic' else report['tally']
    return 1 if t['cases_disagree'] else 0


if __name__ == '__main__':
    sys.exit(main())
