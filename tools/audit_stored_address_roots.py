"""Report functions the game reaches through stored addresses that were never compiled.

usage: audit_stored_address_roots.py --package DIR [--rom ROM] [--allow IMAGE ...] [--json]

DIR is a prepared package with its generated dispatch tables. Exit code 1 if a gap is
left in an image that is not named with --allow.

Why: the literal-root rule (docs/DECISIONS_OVERLAY_LITERAL_ROOTS_01.md) finds a callback
whose address an LDR instruction loads. It does not see a function whose address stands
in a data table (the game loads the table, then the entry). The roster's sort functions
were such a table: 13 entries, one compiled, and every other choice stopped the game.

Rule: a stored, aligned word is a *stored address root* when its value is the address of
an ARM ``STMDB sp!,{...,lr}`` (or, with bit 0 set, a Thumb ``PUSH {...,lr}``) in a loaded
image. Images are the main program, every ROM overlay, and any other code image a bank was
made from (for example code copied to fast memory). Images that share addresses are never
in memory together, so an address stored in one is not looked up in the other. The function
counts as compiled when a bank whose bytes equal that image has a dispatch row for it, at
its own address or, for code the game copies before use, at the address it is copied to.

Not covered: functions that do not save LR (listed as ``leaves``, for a person to read, only
when they stand in a row of stored code addresses), addresses the game computes, and packed
or partial addresses.
Only addresses and names are printed, never game bytes. The ROM is only read.
"""
import argparse
import json
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

ROW = re.compile(r'\{0x([0-9a-fA-F]+)u,\s*([01])u,\s*\w+,\s*&g_validation_\w+\}')
MIN_TABLE_RUN = 3
MIN_COPY_BYTES = 64  # shorter byte matches do not prove that a bank is a copy of image code


def is_push_lr(word):
    """ARM STMDB sp!,{...,lr} (PUSH) with AL condition."""
    return (word & 0xFFFF4000) == 0xE92D4000


def is_thumb_push_lr(half):
    """Thumb PUSH {...,lr}."""
    return (half & 0xFF00) == 0xB500


def words_of(raw):
    return struct.unpack_from('<%dI' % (len(raw) // 4), raw)


def function_at(value, raw, load):
    """(address, mode) if the stored value is the address of an LR-saving function in this image."""
    offset = (value & ~1) - load
    if value & 1:
        if 0 <= offset <= len(raw) - 2 and is_thumb_push_lr(struct.unpack_from('<H', raw, offset)[0]):
            return value & ~1, 'thumb'
    elif not value & 3 and 0 <= offset <= len(raw) - 4 and is_push_lr(struct.unpack_from('<I', raw, offset)[0]):
        return value, 'arm'
    return None


def stored_roots(source_raw, source_load, raw=None, load=None):
    """{(address, mode): [addresses of the stored words]} for functions of one image named in another
    (default: the same) image. Pure function over image bytes; also exercised by authored tests."""
    if raw is None:
        raw, load = source_raw, source_load
    found = {}
    for index, value in enumerate(words_of(source_raw)):
        if load <= value < load + len(raw):
            key = function_at(value, raw, load)
            if key:
                found.setdefault(key, []).append(source_load + 4 * index)
    return found


def table_leaves(raw, load, compiled):
    """Uncompiled ARM addresses without an LR-saving start, standing in a run of MIN_TABLE_RUN or more
    adjacent stored addresses of which at least one is a known function (compiled or LR-saving). The
    first word must be an always-executed instruction; that leaves out tables of text and numbers."""
    words, found, run = words_of(raw), {}, []

    def close():
        if len(run) >= MIN_TABLE_RUN and any((v, 'arm') in compiled or function_at(v, raw, load) for _, v in run):
            for place, value in run:
                if ((value, 'arm') not in compiled and not function_at(value, raw, load)
                        and words[(value - load) // 4] >> 28 == 0xE):
                    found.setdefault((value, 'arm'), []).append(place)
    for index, value in enumerate(words):
        place = load + 4 * index
        # A stored word that is itself compiled code is an instruction, not a table entry.
        if not value & 3 and load <= value < load + 4 * len(words) and (place, 'arm') not in compiled:
            run.append((place, value))
            continue
        close()
        run = []
    close()
    return found


def compiled_keys(images, banks):
    """{image name: compiled (address, mode)} from the banks whose bytes are that image's bytes."""
    compiled = {name: set() for name, _, _ in images}
    for bank_load, bank_raw, keys in banks:
        for name, load, raw in images:
            start = bank_load - load
            if 0 <= start and raw[start:start + len(bank_raw)] == bank_raw:
                compiled[name] |= keys
            elif len(bank_raw) >= MIN_COPY_BYTES:
                start = raw.find(bank_raw)
                while start >= 0:
                    moved = load + start - bank_load
                    compiled[name] |= {(address + moved, mode) for address, mode in keys}
                    start = raw.find(bank_raw, start + 1)
    return compiled


def audit(images, banks):
    """images: [(name, load, raw)]; banks: [(load, raw, {(address, mode)})].

    Returns (gaps, leaves), each [{image, address, mode, stored_at: [[image, address], ...]}]."""
    compiled = compiled_keys(images, banks)
    gaps, leaves = [], []
    for name, load, raw in images:
        missing = {}
        for source, source_load, source_raw in images:
            if source != name and source_load < load + len(raw) and load < source_load + len(source_raw):
                continue  # the two share addresses, so they are never in memory together
            for key, places in stored_roots(source_raw, source_load, raw, load).items():
                if key not in compiled[name]:
                    missing.setdefault(key, []).extend([source, hex(place)] for place in places)
        for out, found in ((gaps, missing), (leaves, {key: [[name, hex(p)] for p in places] for key, places
                                                      in table_leaves(raw, load, compiled[name]).items()})):
            out.extend(dict(image=name, address=hex(address), mode=mode, stored_at=places)
                       for (address, mode), places in sorted(found.items()))
    return gaps, leaves


def read_package(package, rom):
    """Images and banks of a prepared package (ARM9 only) plus the ROM's overlay table."""
    package = Path(package)
    banks = []
    for toml in sorted(package.glob('*.toml')):
        stem = toml.stem
        if stem == 'cpu0':
            binary, dispatch = package / 'image0.bin', package / 'authored_cpu0_dispatch.c'
        elif re.fullmatch(r'(?:copy|wram)_cpu0_\d+', stem):
            binary, dispatch = package / (stem + '.bin'), package / (stem + '_dispatch.c')
        else:
            continue
        load = int(re.search(r'^load_address\s*=\s*(\w+)', toml.read_text(), re.M)[1], 0)
        keys = {(int(a, 16), 'thumb' if t == '1' else 'arm') for a, t in ROW.findall(dispatch.read_text())}
        if not keys:
            raise SystemExit('no dispatch rows read from ' + dispatch.name)
        banks.append((stem, load, binary.read_bytes(), keys))
    main = [b for b in banks if b[0] == 'cpu0']
    if len(main) != 1:
        raise SystemExit('package has no main ARM9 image')
    images = [('main', main[0][1], main[0][2])]
    with Path(rom).open('rb') as f:
        header = f.read(0x200)
        boot = (package / 'boot_header.bin').read_bytes()
        if header[:len(boot)] != boot:
            raise SystemExit('ROM header differs from the package')
        fat = struct.unpack_from('<I', header, 0x48)[0]
        table, size = struct.unpack_from('<2I', header, 0x50)
        for index in range(size // 32):
            f.seek(table + 32 * index)
            number, load, length, _, _, _, file_id, _ = struct.unpack('<8I', f.read(32))
            f.seek(fat + 8 * file_id)
            start, end = struct.unpack('<2I', f.read(8))
            if end - start < length:
                raise SystemExit('overlay %d is stored compressed; not supported here' % number)
            f.seek(start)
            images.append(('overlay%d' % number, load, f.read(length)))
    for stem, load, raw, _ in banks:
        inside = any(0 <= load - l and r[load - l:load - l + len(raw)] == raw for _, l, r in images)
        if not inside:
            images.append((stem, load, raw))  # code copied elsewhere at run time
    return images, [b[1:] for b in banks]


def report(package, rom):
    images, banks = read_package(package, rom)
    gaps, leaves = audit(images, banks)
    return dict(images=len(images), banks=len(banks), gaps=gaps, leaves=leaves)


def open_gaps(result, allowed):
    return [g for g in result['gaps'] if g['image'] not in allowed]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--package', type=Path, required=True)
    ap.add_argument('--rom', type=Path)
    ap.add_argument('--allow', action='append', default=[], metavar='IMAGE',
                    help='image whose gaps are known and accepted, e.g. overlay13; repeatable')
    ap.add_argument('--json', action='store_true')
    a = ap.parse_args(argv)
    if a.rom is None:
        import ivalice_paths
        a.rom = ivalice_paths.ROM
    result = report(a.package, a.rom)
    if a.json:
        print(json.dumps(result, indent=1))
    else:
        print('%d images, %d ARM9 banks' % (result['images'], result['banks']))
        for kind in ('gaps', 'leaves'):
            print('%s: %d' % (kind, len(result[kind])))
            for g in result[kind]:
                at = ', '.join('%s:%s' % tuple(p) for p in g['stored_at'][:4])
                print('  %-10s %s %-5s stored at %s%s' % (g['image'], g['address'], g['mode'], at,
                                                          ' (allowed)' if g['image'] in a.allow else ''))
    left = open_gaps(result, a.allow)
    print('uncompiled functions with a stored address: %d not allowed' % len(left))
    return 1 if left else 0


if __name__ == '__main__':
    sys.exit(main())
