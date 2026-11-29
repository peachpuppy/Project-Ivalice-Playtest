"""Derive a private package that adds exact ARM9 block functions (milestone 1).

Project-side emitter for docs/DECISIONS_WHOLE_FUNCTION_BANKS_01.md. The pinned
translator is run unchanged on a small configuration whose entry points cover
whole guest ranges instead of single instructions. Its C output is then
post-processed here:

* Only two kinds of exit are rewritten: the check that ends an instruction and
  falls through to the next label of the same function, and the check before an
  internal ``goto`` (with its ``runtime_slice_yield`` line removed). Each becomes
  ``if (runtime_unwinding() && !ivalice_block_continue()) return;``. Every other
  exit stays exactly as the per-instruction bank has it.
* For every instruction, the code that can run in per-instruction mode (its label
  up to each ``if (runtime_unwinding()) return;``) must be textually identical to
  the existing per-instruction function in ``authored_cpu0.c``. The runtime only
  uses a block row when the ordinary selector picked exactly that verified
  function, so the block executes the same C statements, just without returning
  to the scheduler between instructions when an ordinary turn would choose the
  same thing anyway. One known difference is ignored and counted: the translator
  adds ``runtime_trace_event(RUNTIME_TRACE_BRANCH, ...)`` before internal
  branches. That inline call returns at once while ``g_runtime_deep_trace`` is 0,
  which the runtime requires before it enables blocks.

Nothing is written into the source package. The derived package is a new
directory: a copy of the source package's top-level files plus
``blocks_cpu0.c`` and ``blocks_cpu0_rows.c``, with profile.cmake,
private_main.c and preparation.json extended to use them. No header is added:
the build tool would require one for a ``*_dispatch.c`` name, and a header the
other packages do not own would stop their builds from the shared compiler
mirror. The runtime uses the block table only when IVALICE_DEV_BLOCKS=1.

The pinned translator executable is given with ``--translator`` or the
IVALICE_BLOCK_BANK_TRANSLATOR environment variable; there is no built-in path.

usage:
  prepare_block_bank.py --package SRC --out NEW --translator NDS_RECOMPILE
                        --range 0x0201016C:0x02010194:arm [...]
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

TRANSLATOR_ENV = 'IVALICE_BLOCK_BANK_TRANSLATOR'
BANK = 'blocks_cpu0'
CHECK = 'if (runtime_unwinding()) return;'
CONTINUE = 'if (runtime_unwinding() && !ivalice_block_continue()) return;'
FUNC_START = re.compile(r'^void (\w+)\(void\) \{$')
LABEL = re.compile(r'^L_([0-9A-F]{8}):$')
SLICE = re.compile(r'^(\s*)if \(runtime_slice_yield\(\)\) \{ g_cpu\.R\[15\] = 0x([0-9A-F]{8})u; return; \}$')
GOTO = re.compile(r'^(\s*)goto L_([0-9A-F]{8});$')
TRACE = re.compile(r'^\s*runtime_trace_event\(RUNTIME_TRACE_BRANCH, 0x[0-9A-F]{8}u, 0x[0-9A-F]{8}u, 0u, 0u\);$')


def fail(message):
    raise SystemExit('prepare_block_bank: ' + message)


def parse_range(text):
    try:
        start, end, mode = text.split(':')
        start, end = int(start, 0), int(end, 0)
    except ValueError:
        fail('range must be START:END:arm|thumb, got ' + text)
    if mode not in ('arm', 'thumb') or end <= start or start & (3 if mode == 'arm' else 1) or end - start > 0x4000:
        fail('invalid range ' + text)
    return start, end, mode


def functions(lines):
    """Map function name -> list of body lines (without the opening/closing lines)."""
    found, name, body = {}, None, None
    for line in lines:
        if name is None:
            m = FUNC_START.match(line)
            if m:
                name, body = m.group(1), []
        elif line == '}':
            found[name] = body
            name = None
        else:
            body.append(line)
    return found


def live_segments(body):
    """Split a function body into per-instruction segments keyed by label address.

    Lines after an unwinding check at the same or deeper indentation are dropped:
    in per-instruction mode that flag is always set there, so they never run.
    """
    segments, current, dead = {}, None, None
    for line in body:
        m = LABEL.match(line)
        if m:
            current, dead = int(m.group(1), 16), None
            segments[current] = []
            continue
        if current is None:
            continue
        indent = len(line) - len(line.lstrip(' '))
        if dead is not None:
            if line.strip() and indent < dead:
                dead = None
            else:
                continue
        segments[current].append(line)
        if line.strip() in (CHECK, CONTINUE):
            dead = indent
    return segments


def rewrite(body, inside):
    """Turn in-block fall-through and internal-branch exits into boundary checks."""
    out, rewrites = [], 0
    i = 0
    while i < len(body):
        line = body[i]
        if line.strip() == CHECK and i + 1 < len(body):
            nxt = body[i + 1]
            label = LABEL.match(nxt)
            slice_line = SLICE.match(nxt)
            if label and int(label.group(1), 16) in inside:
                out.append(line.replace(CHECK, CONTINUE)); rewrites += 1; i += 1; continue
            if slice_line and i + 2 < len(body):
                goto = GOTO.match(body[i + 2])
                target = int(slice_line.group(2), 16)
                if goto and int(goto.group(2), 16) == target and target in inside:
                    out.append(line.replace(CHECK, CONTINUE)); out.append(body[i + 2]); rewrites += 1; i += 3; continue
        out.append(line)
        i += 1
    return out, rewrites


def per_instruction_bodies(path, names):
    wanted, found = set(names), {}
    with open(path, 'r', newline='') as source:
        name, body = None, None
        for raw in source:
            line = raw.rstrip('\r\n')
            if name is None:
                m = FUNC_START.match(line)
                if m and m.group(1) in wanted:
                    name, body = m.group(1), []
            elif line == '}':
                found[name] = body
                name = None
                if len(found) == len(wanted):
                    break
            else:
                body.append(line)
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--package', type=Path, required=True)
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--range', action='append', required=True, type=parse_range)
    ap.add_argument('--translator', type=Path, default=None,
                    help='pinned nds_recompile executable (or set %s)' % TRANSLATOR_ENV)
    a = ap.parse_args()
    if a.translator is None:
        if not os.environ.get(TRANSLATOR_ENV):
            fail('give --translator or set ' + TRANSLATOR_ENV)
        a.translator = Path(os.environ[TRANSLATOR_ENV])
    if not a.translator.is_file():
        fail('translator not found: ' + str(a.translator))
    src, out = a.package.resolve(), a.out.resolve()
    if not (src / 'preparation.json').is_file() or not (src / 'cpu0.toml').is_file():
        fail('source package lacks preparation.json/cpu0.toml')
    if out.exists():
        fail('output package already exists: ' + str(out))
    if out.parent != src.parent:
        fail('derived package must sit next to the source package')
    ranges = sorted(a.range)
    for (s0, e0, _), (s1, _, _) in zip(ranges, ranges[1:]):
        if s1 < e0:
            fail('ranges overlap')

    work = out.parent / (out.name + '.block-work')
    if work.exists():
        shutil.rmtree(work)
    work.mkdir()
    header = []
    for line in (src / 'cpu0.toml').read_text().splitlines():
        if line.startswith('[[entry_point]]'):
            break
        header.append(line.replace('id="authored_cpu0"', 'id="%s"' % BANK))
    names = {}
    for start, end, mode in ranges:
        name = 'blk_%x_%s' % (start, mode)
        names[name] = (start, end, mode)
        header += ['[[entry_point]]', 'addr=%d' % start, 'mode="%s"' % mode, 'name="%s"' % name, 'size=%d' % (end - start)]
    config = work / (BANK + '.toml')
    config.write_text('\n'.join(header) + '\n')
    with (work / 'translate.log').open('w') as log:
        subprocess.run([str(a.translator), '--config', str(config), '--bin', str(src / 'image0.bin'), '--out', str(work),
                        '--bank', BANK, '--validate-live-bytes', '--inline-leaf-max-insns', '0'],
                       stdout=log, stderr=subprocess.STDOUT, check=True, timeout=120,
                       env=dict(os.environ, NDSRECOMP_NO_RELOC_SCAN='1'))

    body_lines = (work / (BANK + '.c')).read_text().splitlines()
    generated = functions(body_lines)
    block_funcs = {BANK + '_' + n: n for n in names}
    missing = [f for f in block_funcs if f not in generated]
    if missing:
        fail('translator did not emit ' + ', '.join(missing))

    # Rewrite continuation points and collect each instruction's live segment.
    rewritten, segments, report = {}, {}, {}
    for fname, short in block_funcs.items():
        start, end, mode = names[short]
        body = generated[fname]
        labels = [int(m.group(1), 16) for m in map(LABEL.match, body) if m]
        if not labels or labels[0] != start or any(not (start <= x < end) for x in labels):
            fail('unexpected labels in ' + fname)
        new_body, count = rewrite(body, set(labels))
        rewritten[fname] = new_body
        segments[fname] = live_segments(body)
        report[fname] = dict(start='0x%08X' % start, end='0x%08X' % end, mode=mode,
                             instructions=len(labels), continuation_points=count)

    # Verify every instruction against the existing per-instruction function.
    wanted = {}
    for fname, short in block_funcs.items():
        mode = names[short][2]
        for pc in segments[fname]:
            wanted['authored_cpu0_dev_%x_%s' % (pc, mode)] = (fname, pc)
    reference = per_instruction_bodies(src / 'authored_cpu0.c', wanted)
    absent = sorted(set(wanted) - set(reference))
    if absent:
        fail('no per-instruction function for ' + ', '.join(absent[:5]))
    ignored = 0
    for ref_name, (fname, pc) in wanted.items():
        ref = live_segments(reference[ref_name]).get(pc)
        mine = segments[fname][pc]
        trace = [l for l in mine if TRACE.match(l)]
        ignored += len(trace)
        if ref is None or [l for l in ref if not TRACE.match(l)] != [l for l in mine if not TRACE.match(l)]:
            fail('emission differs from %s at 0x%08X' % (ref_name, pc))

    # Final block source: block functions only, header declarations inlined.
    decls = ['void %s(void);' % f for f in block_funcs]
    c_out = ['/* Derived by tools/prepare_block_bank.py from nds_recompile output; see that tool. */',
             '#include "runtime_arm.h"', 'int ivalice_block_continue(void);'] + decls + ['']
    for fname in block_funcs:
        c_out += ['void %s(void) {' % fname] + rewritten[fname] + ['}', '']
    # Dispatch: keep validation records and rows of block functions only.
    dispatch = (work / (BANK + '_dispatch.c')).read_text().splitlines()
    rows = [l for l in dispatch if l.strip().startswith('{0x') and any(f + ',' in l for f in block_funcs)]
    used = set(re.findall(r'&(g_validation_\w+)\}', '\n'.join(rows)))
    keep_arrays = {u + '_bytes' for u in used}
    d_out = ['/* Derived by tools/prepare_block_bank.py from nds_recompile output. */', '#include "runtime_arm.h"'] + decls
    i = 0
    while i < len(dispatch):
        line = dispatch[i]
        m = re.match(r'^static const uint8_t (g_validation_\w+_bytes)\[\] = \{$', line)
        if m:
            j = dispatch.index('};', i)
            if m.group(1) in keep_arrays:
                d_out += dispatch[i:j + 1] + ['']
            i = j + 1
            continue
        m = re.match(r'^static const NdsStaticValidation (g_validation_\w+) = ', line)
        if m and m.group(1) in used:
            d_out += [line, '']
        i += 1
    verified = []
    for row in rows:
        m = re.match(r'\s*\{0x([0-9A-F]{8})u, ([01])u, (\w+), ', row)
        pc, thumb, fname = int(m.group(1), 16), int(m.group(2)), m.group(3)
        verified.append('authored_cpu0_dev_%x_%s' % (pc, 'thumb' if thumb else 'arm'))
    d_out += ['void %s(void);' % v for v in sorted(set(verified))]
    d_out += ['const NdsDispatchEntry g_dispatch_%s[] = {' % BANK] + rows + ['};',
              'const unsigned g_dispatch_%s_len = %du;' % (BANK, len(rows)),
              '/* Per row: the per-instruction function this block code was verified against. */',
              'void (*const g_block_verified_%s[])(void) = {' % BANK] + ['    %s,' % v for v in verified] + ['};', '']

    # Derived package: copy top-level files, then add/extend.
    out.mkdir()
    for f in src.iterdir():
        if f.is_file():
            shutil.copy2(f, out / f.name)
    (out / (BANK + '.c')).write_text('\n'.join(c_out) + '\n')
    (out / (BANK + '_rows.c')).write_text('\n'.join(d_out) + '\n')
    profile = (out / 'profile.cmake').read_text()
    m = re.search(r'set\(dev_cpu0_extra_sources ([^\n]*)\)', profile)
    if not m:
        fail('profile.cmake lacks dev_cpu0_extra_sources')
    added = ' "${CMAKE_CURRENT_LIST_DIR}/%s.c" "${CMAKE_CURRENT_LIST_DIR}/%s_rows.c"' % (BANK, BANK)
    profile = profile[:m.end(1)] + added + profile[m.end(1):]
    (out / 'profile.cmake').write_text(profile)
    main_c = (out / 'private_main.c').read_text()
    hook = '#include "extra_banks.inc"\n'
    bind = 'private_bind_banks(&p);'
    if main_c.count(hook) != 1 or main_c.count(bind) != 1:
        fail('private_main.c layout not recognized')
    main_c = main_c.replace(hook, hook + 'extern const NdsDispatchEntry g_dispatch_%s[];extern const unsigned g_dispatch_%s_len;'
                            'extern void (*const g_block_verified_%s[])(void);\n' % (BANK, BANK, BANK))
    main_c = main_c.replace(bind, bind + 'p.blocks[0]=(DevBlockBank){g_dispatch_%s,g_block_verified_%s,g_dispatch_%s_len};'
                            % (BANK, BANK, BANK))
    (out / 'private_main.c').write_text(main_c)
    receipt = dict(tool='tools/prepare_block_bank.py', source_package=str(src), translator=str(a.translator),
                   translator_sha256=hashlib.sha256(a.translator.read_bytes()).hexdigest(),
                   blocks=report, rows=len(rows), verified_instructions=len(wanted), ignored_noop_trace_events=ignored,
                   files={n: hashlib.sha256((out / n).read_bytes()).hexdigest()
                          for n in (BANK + '.c', BANK + '_rows.c', 'profile.cmake', 'private_main.c')})
    prep = json.loads((out / 'preparation.json').read_text())
    prep['block_bank'] = receipt
    (out / 'preparation.json').write_text(json.dumps(prep, indent=2))
    (out / 'block-bank.json').write_text(json.dumps(receipt, indent=2))
    shutil.rmtree(work)
    print(json.dumps(dict(out=str(out), blocks=report, rows=len(rows), verified=len(wanted)), indent=1))


if __name__ == '__main__':
    main()
