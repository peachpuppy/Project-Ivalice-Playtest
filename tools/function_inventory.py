"""Guest-function inventory and progress table.

Reads a private package (generated banks and their entry lists), the owned ROM
(only its overlay table and overlay bytes) and any differential-test reports,
then lists every guest function it can find with five stages:

  found       entry address and size, from static analysis (tools/difftest/guest_functions.py)
  translated  every instruction of the function has a native entry in the package's banks
  verified    the function ran in the differential tests and every comparable case agreed
  replaced    a native replacement (hook) exists for it in native mode
  named       it has a confirmed name in our documentation

Per-function data is written to a private folder (addresses and counts only, no
code bytes). The summary table goes to docs/FUNCTION_PROGRESS.md.

usage:
  python -B tools/function_inventory.py --package <private package> --out <private folder>
         [--difftest <rows.json> ...] [--doc docs/FUNCTION_PROGRESS.md]
"""
import argparse
import datetime
import json
from pathlib import Path
import struct
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / 'difftest'))
import guest_functions as gf  # noqa: E402
import ivalice_paths

REPO = HERE.parent
DEFAULT_ROM = ivalice_paths.ROM
LOAD7 = 'ARM7 load image (mostly runs from the copies below; not in totals)'
PAUSE_FILE = ivalice_paths.PAUSE_FILE

# Native-mode replacements, from the native-mode work recorded in the handoff
# (table search and touch-panel wait, MI copies, card page drain).
REPLACEMENTS = [
    (0x020B1888, 0x020B1889, 'table search (native search hook)'),
    (0x0200DFF0, 0x0200DFF1, 'touch-panel busy wait (TP wait hook)'),
    (0x020093B8, 0x02009654, 'MI copy/fill family (MI hooks)'),
    (0x02010100, 0x02010101, 'card CPU-path page read; loop 0x0201016C drained natively'),
]
# Names confirmed in our own documentation (address -> name, source).
NAMES = {
    0x0201EB38: ('MATH_InitRand32', 'docs/DEV_LOG_NATIVE_COMPARE_20261123.md'),
    0x0200DFF0: ('TP_WaitBusy', 'planning handoff, native-mode candidates'),
    0x020093E0: ('MIi_CpuCopy16', 'planning handoff, native-mode candidates'),
}


def read_rom_overlays(rom):
    with open(str(rom), 'rb') as src:
        header = src.read(0x170)
        fat_o, fat_s, ov_o, ov_s = struct.unpack_from('<4I', header, 0x48)
        src.seek(fat_o)
        fat = src.read(fat_s)
        src.seek(ov_o)
        table = src.read(ov_s)
        out = []
        for i in range(ov_s // 32):
            ident, base, size, bss, _, _, file_id, flags = struct.unpack_from('<8I', table, i * 32)
            start, end = struct.unpack_from('<2I', fat, file_id * 8)
            if flags & 0x01000000:
                out.append({'id': ident, 'base': base, 'size': size, 'data': None, 'note': 'compressed'})
                continue
            src.seek(start)
            out.append({'id': ident, 'base': base, 'size': size, 'data': src.read(end - start), 'note': ''})
    return out


def bank_rows(package, bank):
    return gf.load_dispatch(package / (bank + '_dispatch.c'))


def entries_of(package, banks):
    out = {}
    for bank in banks:
        for addr, thumb, fn in bank_rows(package, bank):
            out.setdefault((addr, thumb), (bank, fn))
    return out


def regions(package, rom):
    """Yields (region name, data, base, entries) for every code region we can analyse."""
    prep = json.loads((package / 'preparation.json').read_text())
    extra = {e['id']: e for e in prep.get('extra_banks', [])}
    image0 = (package / 'image0.bin').read_bytes()
    yield 'ARM9 resident image', image0, 0x02000000, gf.resident_entries(package, len(image0), 'cpu0', 0x02000000)
    overlay_banks = {}
    other9 = []
    for toml in sorted(package.glob('copy_cpu0_*.toml')):
        load, size, _ = gf.bank_header(toml)
        meta = extra.get(toml.stem, {})
        if 'overlay_id' in meta:
            overlay_banks.setdefault(meta['overlay_id'], []).append(toml.stem)
        elif load != 0x02000000:
            other9.append(toml.stem)
    for ov in read_rom_overlays(rom):
        entries = entries_of(package, overlay_banks.get(ov['id'], []))
        name = 'ARM9 overlay %d' % ov['id']
        if ov['data'] is None:
            yield name + ' (compressed, not analysed)', b'', ov['base'], entries
        else:
            yield name, ov['data'], ov['base'], entries
    # Copied code: chunks overlap and a function's entries can live in another
    # chunk's bank, so every chunk is analysed against the union of its CPU's
    # copy banks (the same rule the differential tests use).
    copies9 = entries_of(package, other9)
    for bank in other9:
        load, size, _ = gf.bank_header(package / (bank + '.toml'))
        data = (package / (bank + '.bin')).read_bytes()
        yield 'ARM9 copied code (ITCM and other copies)', data, load, copies9
    image1 = (package / 'image1.bin').read_bytes()
    base1 = gf.bank_header(package / 'cpu1.toml')[0]
    yield LOAD7, image1, base1, gf.resident_entries(package, len(image1), 'cpu1', base1)
    copy7 = [t for pattern in ('wram_cpu1_*.toml', 'copy_cpu1_*.toml') for t in sorted(package.glob(pattern))
             if gf.bank_header(t)[0] != base1]
    copies7 = entries_of(package, ['authored_cpu1'] + [t.stem for t in copy7])
    for toml in copy7:
        load, size, _ = gf.bank_header(toml)
        data = (package / (toml.stem + '.bin')).read_bytes()
        yield 'ARM7 copied code (WRAM and other copies)', data, load, copies7


def load_verification(paths):
    """{(region tag, start, thumb): {'agree': n, 'disagree': n, ...}} from difftest rows.

    The region tag comes from the report.json next to each rows.json
    (resident, overlay:N or arm7); older reports without one are resident."""
    out = {}
    for path in paths:
        report = Path(path).parent / 'report.json'
        tag = json.loads(report.read_text()).get('region', 'resident') if report.is_file() else 'resident'
        for row in json.loads(Path(path).read_text()):
            key = (tag, int(row['function'], 16), bool(row['thumb']))
            v = out.setdefault(key, {'agree': 0, 'disagree': 0, 'unaligned_disagree': 0, 'gap': 0})
            v['agree'] += row['agree']
            v['disagree'] += row['disagree']
            v['unaligned_disagree'] += row.get('unaligned_disagree', 0)
            v['gap'] += row.get('native_gap', 0)
    return out


def region_tag(region):
    if region == 'ARM9 resident image':
        return 'resident'
    if region.startswith('ARM9 overlay '):
        return 'overlay:' + region.split()[2]
    if region.startswith('ARM7'):
        return 'arm7'
    return None


def build(package, rom, difftests):
    verified = load_verification(difftests)
    functions, seen = [], set()
    for region, data, base, entries in regions(package, rom):
        if not data:
            continue
        found = gf.discover(data, base, entries, include_unvalidated=True)
        for f in found:
            key = (region, f['start'], f['thumb'])
            if key in seen:
                continue  # overlapping copied chunks find the same function more than once
            seen.add(key)
            v = verified.get((region_tag(region), f['start'], f['thumb']))
            replaced = [why for lo, hi, why in REPLACEMENTS if region == 'ARM9 resident image' and lo <= f['start'] < hi]
            name = NAMES.get(f['start']) if region == 'ARM9 resident image' else None
            functions.append({
                'region': region, 'start': '0x%08X' % f['start'], 'size': f['size'],
                'mode': 'thumb' if f['thumb'] else 'arm', 'instructions': f['instruction_count'],
                'evidence': f['evidence'], 'shape': f['class'],
                'translated': f['props']['untranslated'] == 0 and f['class'] != 'unbounded',
                'untranslated_instructions': f['props']['untranslated'],
                'verified': bool(v and v['disagree'] == 0 and v['agree'] > 0),
                'misaligned_halfword_difference': bool(v and v['unaligned_disagree'] > 0),
                'verification': v, 'replacement': replaced[0] if replaced else None,
                'name': name[0] if name else None, 'name_source': name[1] if name else None})
    return functions


def summarize(functions):
    order, rows = [], {}
    for f in functions:
        r = f['region']
        if r not in rows:
            order.append(r)
            rows[r] = {'found': 0, 'arm': 0, 'thumb': 0, 'high_confidence': 0, 'translated': 0, 'verified': 0,
                       'replaced': 0, 'named': 0, 'misaligned': 0}
        s = rows[r]
        s['found'] += 1
        s[f['mode']] += 1
        s['high_confidence'] += int(f['evidence'] != 'unvalidated_call_target')
        s['translated'] += int(f['translated'])
        s['verified'] += int(f['verified'])
        s['misaligned'] += int(f['verified'] and f['misaligned_halfword_difference'])
        s['replaced'] += int(bool(f['replacement']))
        s['named'] += int(bool(f['name']))
    return order, rows


def pct(n, d):
    return '%d (%.0f%%)' % (n, 100.0 * n / d) if d else '0'


def write_doc(path, functions, package_name, difftests):
    order, rows = summarize(functions)
    total = {k: sum(r[k] for name, r in rows.items() if name != LOAD7) for k in next(iter(rows.values()))}
    date = datetime.date.today().isoformat()
    lines = [
        '# Function progress', '',
        'Generated by `tools/function_inventory.py` on %s from private package `%s`. ' % (date, package_name) +
        'Counts and addresses only; per-function data stays in the private folder. Do not edit by hand: rerun the tool.', '',
        '**%d functions found, %s translated, %s verified by differential tests, %d with a native replacement, %d named.**'
        % (total['found'], pct(total['translated'], total['found']), pct(total['verified'], total['found']),
           total['replaced'], total['named']), '',
        '| Region | Found | ARM / Thumb | High-confidence starts | Translated | Verified | Native replacement | Named |',
        '|---|---:|---:|---:|---:|---:|---:|---:|']
    for r in order:
        s = rows[r]
        lines.append('| %s | %d | %d / %d | %d | %s | %s | %d | %d |' % (
            r, s['found'], s['arm'], s['thumb'], s['high_confidence'], pct(s['translated'], s['found']),
            pct(s['verified'], s['found']), s['replaced'], s['named']))
    lines.append('| **Total** | **%d** | %d / %d | %d | **%s** | **%s** | **%d** | **%d** |' % (
        total['found'], total['arm'], total['thumb'], total['high_confidence'], pct(total['translated'], total['found']),
        pct(total['verified'], total['found']), total['replaced'], total['named']))
    lines += ['', 'Differential-test reports merged: %d. Of the verified functions, %d also showed the known '
              'misaligned-halfword difference (the translator uses the ARM7 rule for a misaligned `LDRH`/`LDRSH`; see '
              '`docs/DESIGN_FUNCTION_DIFFERENTIAL_TESTS_01.md`). They agree everywhere else. The difference comes from random '
              'test pointers: the game made no misaligned halfword access in the battle and walk checks '
              '(`docs/DEV_LOG_MISALIGNED_HALFWORD_20261124.md`).'
              % (len(difftests), total['misaligned']), '',
              '## What each column means', '',
              '- **Found**: a function start and its size, from static analysis of the code bytes. '
              'Nothing is executed to find it.',
              '- **High-confidence starts**: starts confirmed by a translated call site or a translated prologue. '
              'The rest come from `BL` instructions in stretches the translator never decoded, so a few may be data '
              'that happens to look like a call.',
              '- **Translated**: every instruction the analysis reached has a native entry in the package. '
              'This is "the code was generated", not "it was checked".',
              '- **Verified**: the function ran in the function-level differential tests '
              '(`docs/DESIGN_FUNCTION_DIFFERENTIAL_TESTS_01.md`) and every comparable case agreed with the independent '
              'reference interpreter (calls stubbed). ARM9 code is checked against an ARMv5TE reference, ARM7 code '
              'against an ARMv4T one. Functions that use jump tables or computed branches are included where every reached instruction has a native entry.',
              '- **Native replacement**: native mode replaces this function or a loop inside it with direct host work.',
              '- **Named**: a name confirmed in our documentation. Most functions have no name yet.', '',
              '## How functions are found', '',
              '1. **Call targets.** Every ARM `BL`/`BLX` and every Thumb `BL`/`BLX` pair names the start of a function. '
              'A call site counts only if the translator also decoded an instruction there, so data that merely '
              'looks like a call is ignored.',
              '2. **Prologues.** An instruction that saves the return address on the stack '
              '(`stmdb sp!, {..., lr}` or `push {..., lr}`) starts a function even if nothing calls it directly '
              '(callbacks, tables).',
              '3. **Untranslated stretches.** Where the translator decoded nothing, unconditional ARM `BL` words are '
              'still used, as lower-confidence starts.',
              '4. Each start is followed through its branches until every path returns, jumps away or calls out. '
              'That gives its size and shape.', '',
              '## How confident the counts are', '',
              '- **Undercount.** Functions reached only through pointers (callbacks, jump tables, virtual-style tables) '
              'and without a stack-saving prologue are missed. Small leaf functions are the usual case. Overlay '
              'functions called only from other overlays or the resident image can also be missed, because calls are '
              'only followed inside one region at a time.',
              '- **Overcount.** A prologue in the middle of a function, or a mis-decoded data word, can add a start. '
              'The "high-confidence" column excludes the weakest evidence.',
              '- **Shared tails.** Functions that fall into each other are split at the next known start.',
              '- **Copied code.** ITCM, WRAM and ARM7 copies are analysed per copied chunk; a function that crosses a '
              'chunk edge is counted but cannot be marked translated.',
              '- **ARM7 is the least certain.** Most ARM7 code runs from copies, and most of its starts come from the '
              'lower-confidence `BL` scan. Thumb starts are only found at translated call sites, so ARM7 Thumb code '
              'that was never translated is not counted at all. The ARM7 load image row overlaps the copies and is '
              'left out of the totals.',
              '- **Translated** is exact for what was found: it checks the package\'s own entry lists.',
              '- **Verified** is a strong but partial claim: it covers the seeded inputs tried, with calls stubbed and '
              'memory sandboxed. It does not prove timing or hardware behaviour.', '']
    Path(path).write_text('\n'.join(lines), encoding='utf-8')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--rom', type=Path, default=DEFAULT_ROM)
    parser.add_argument('--out', type=Path, required=True, help='private folder for per-function data')
    parser.add_argument('--difftest', type=Path, action='append', default=[], help='rows.json from function_difftest.py')
    parser.add_argument('--doc', type=Path, default=REPO / 'docs' / 'FUNCTION_PROGRESS.md')
    args = parser.parse_args()
    if PAUSE_FILE.exists():
        raise SystemExit('Maple mode: PAUSED.txt exists; nothing is run.')
    out = args.out.resolve()
    try:
        out.relative_to(REPO.resolve())
        raise SystemExit('Per-function data must stay outside the repository')
    except ValueError:
        pass
    package = args.package.resolve()
    functions = build(package, args.rom, args.difftest)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'functions.json').write_text(json.dumps(functions, indent=1))
    order, rows = summarize(functions)
    (out / 'summary.json').write_text(json.dumps({'package': package.name, 'regions': rows}, indent=1))
    write_doc(args.doc, functions, package.name, args.difftest)
    for r in order:
        print(r, json.dumps(rows[r]))


if __name__ == '__main__':
    main()
