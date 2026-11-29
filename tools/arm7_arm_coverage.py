"""Count missing ARM7 ARM rows reached by an exact emitted link in an identified image."""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re

from native_arm_admission import metadata
import prepare_private_resident_links as links


# Recognize the pinned emitter's ordinary ARM bodies and real calls to the named slot.
_ARM_FUNCTION = re.compile(r'^/\* 0x([0-9A-Fa-f]{8})  mode=arm  end=0x([0-9A-Fa-f]{8})[^\n]*\*/\n'
                           r'(?:NDS_HLE_BODY_STORAGE )?void (\w+)\(void\) \{\n(.*?)^\}', re.M | re.S)
_ARM_LABEL = re.compile(r'^L_([0-9A-Fa-f]{8}):\n[ \t]*/\* (?i:\1  \1) A [^\n]*? \*/\n', re.M)
_USED_SLOT = re.compile(links.LINK.pattern +
                        r'\s*;\s*runtime_link_(branch|call|fallthrough)\s*\(\s*&_lnk_\1_\2\s*\)\s*;')


def instruction_kind(word):
    """A positive ARMv4T subset. Metadata alone also describes out-of-scope forms."""
    if type(word) is not int or not 0 <= word <= 0xffffffff or word >> 28 == 15:
        return None
    op = word & 0x0fffffff
    if op == 0x01a0f00e:  # MOV pc,lr, S clear, no shift or mode exchange.
        return 'return'
    if op == 0x01a0e00f:  # Canonical MOV lr,pc interworking-call prelude.
        return 'data'
    if op & 0x0ff0f0f0 == 0x00000090:  # MUL, flags clear and unused accumulator zero.
        rd, rs, rm = (op >> 16) & 15, (op >> 8) & 15, op & 15
        if 15 in (rd, rs, rm) or rd == rm:  # ARM7TDMI register restrictions.
            return None
        return metadata(word)['kind']
    if op & 0x0ff0f0f0 == 0x01100010:  # TST Rn,Rm,LSL Rs, unused Rd zero.
        if 15 in ((op >> 16) & 15, (op >> 8) & 15, op & 15):
            return None
        return metadata(word)['kind']
    if op >> 25 == 5 or (op & 0x0ffffff0 == 0x012fff10 and op & 15 != 15):
        return metadata(word)['kind']  # B, BL or BX r0..lr.
    rn, rd = (op >> 16) & 15, (op >> 12) & 15
    if op >> 25 == 4:  # LDM/STM without PC, user-bank/SPSR or base alias.
        registers=op&0xffff
        if rn==15 or not registers or registers&0x8000 or op&(1<<22) or op&(1<<21) and registers&(1<<rn):
            return None
        return metadata(word)['kind']
    if op >> 26 == 1:  # LDR/STR word/byte; no unprivileged or PC transfer.
        if rd==15 or not op&(1<<24) and op&(1<<21):
            return None
        if op&(1<<25) and (op&(1<<4) or op&15==15):
            return None
        if op&(1<<25) and rn==op&15 and (op&(1<<21) or not op&(1<<24)):
            return None  # Writeback cannot alias the register supplying its offset.
        if rn==15 and (not op&(1<<20) or not op&(1<<24) or op&(1<<21) or op&(1<<25)):
            return None  # Only immediate non-writeback PC-relative loads.
        if rn==rd and (op&(1<<21) or not op&(1<<24)):
            return None
        return metadata(word)['kind']
    if op&0x0e0000f0==0x000000b0:  # Unsigned halfword only; not v5 LDRD/STRD.
        immediate=bool(op&(1<<22));writeback=bool(op&(1<<21) or not op&(1<<24))
        if rd==15 or not op&(1<<24) and op&(1<<21) or not immediate and (op&0xf00 or op&15==15):
            return None
        if rn==15 and (not immediate or not op&(1<<20) or writeback):
            return None
        if writeback and rn==rd:
            return None
        if writeback and not immediate and rn==op&15:
            return None
        return metadata(word)['kind']
    if op >> 26:
        return None
    opcode = (op >> 21) & 15
    if rn == 15 or rd == 15:
        return None
    if opcode in (13,15) and rn != 0:  # MOV/MVN unused field must be zero.
        return None
    if opcode in (8,9,10,11) and (rd != 0 or not op & (1 << 20)):
        return None
    if not op & (1 << 25) and (op & (1<<4) or op & 15 == 15):
        return None  # Immediate shifts only; excludes misc/multiply encodings.
    return metadata(word)['kind']


def _word(raw, load, pc):
    offset = pc - load
    if pc & 3 or not 0 <= offset <= len(raw) - 4:
        return None
    return int.from_bytes(raw[offset:offset+4], 'little')


def emitted_edges(raw, load, own_keys, source):
    """Yield (origin, ARM destination, slot type) from this bank's registered ARM labels."""
    code, comments = links._code_mask(source)
    for fn in _ARM_FUNCTION.finditer(source):
        if fn.start() not in comments or code[fn.start(3):fn.end(3)] != fn[3]:
            continue
        first, end = int(fn[1], 16), int(fn[2], 16)
        if first & 3 or not load <= first < end <= load + len(raw):
            continue
        raw_body = fn[4]
        body = code[fn.start(4):fn.end(4)]
        labels = list(links.ALL_LABEL.finditer(body))
        for index, label in enumerate(labels):
            pc = int(label[1], 16)
            if ((pc, 'arm') not in own_keys or not first <= pc <= end - 4
                    or not _ARM_LABEL.match(raw_body, label.start())):
                continue
            word = _word(raw, load, pc)
            kind = instruction_kind(word)
            if kind is None:
                continue
            stop = labels[index+1].start() if index+1 < len(labels) else len(body)
            for slot in _USED_SLOT.finditer(body, label.end(), stop):
                ident, suffix, target, call = int(slot[1], 16), slot[2], int(slot[3], 16), slot[4]
                if target > 0xffffffff or target & 3:
                    continue
                if suffix == 'f':
                    falls = word >> 28 < 14 or kind not in ('return','branch','tail')
                    if falls and call == 'fallthrough' and ident == target == ((pc + 4) & 0xffffffff):
                        yield pc, target, suffix
                elif ident == pc and (suffix, call, kind) in (('b','branch','branch'), ('c','call','call')):
                    edge = links.branch_target(raw, load, pc, 'arm', cpu=1)
                    if edge is not None and edge[1] == 'arm' and target == (edge[0] & 0xffffffff):
                        yield pc, target, suffix


def plan_mapping(windows, read_source):
    """All windows must already have one CPU, immutable source image and relocation."""
    known = set().union(*(keys for name, load, raw, keys in windows))
    targets = set()
    evidence = Counter()
    for name, load, raw, keys in windows:
        if any(mode == 'arm' for _, mode in keys):
            for _, target, slot in emitted_edges(raw, load, keys, read_source(name)):
                if (target, 'arm') not in known:
                    targets.add(target)
                    evidence[slot] += 1
    selected = defaultdict(list)
    counts = Counter()
    for target in sorted(targets):
        # Choose one whole verified slice; a word cannot straddle two source files.
        candidates = [(len(raw), name, raw, load) for name, load, raw, _ in windows
                      if load <= target <= load + len(raw) - 4]
        if not candidates:
            counts['outside_verified_window'] += 1
            continue
        _, name, raw, load = min(candidates, key=lambda item: item[:2])
        word = _word(raw, load, target)
        if any(_word(data, start, target) != word for _, _, data, start in candidates):
            raise ValueError('overlapping slices disagree on immutable ARM instruction')
        kind = instruction_kind(word)
        if kind is None:
            counts['outside_instruction_subset'] += 1
            continue
        selected[name].append(target)
        counts['eligible_' + kind] += 1
    return dict(missing_link_targets=len(targets), eligible_arm_rows=sum(map(len, selected.values())),
                references=dict(evidence), classifications=dict(counts), selected=dict(selected))


def inspect(package):
    """Read only the existing CPU1 source/config/dispatch proofs. No bank is prepared."""
    import prepare_private_cpu1_links as cpu1
    meta = json.loads((package/'preparation.json').read_text())
    links.region.parent_files(meta)  # Validate unique bank identifiers before using them as file names.
    _, original, copies = cpu1.verified_inputs(package, meta)
    image = meta['images'][1]
    resident = ['authored_cpu1'] + [b['id'] for b in meta.get('extra_banks', [])
                                    if b['cpu'] == 1 and b.get('source_kind') == 'resident_initial_image']
    def source(name):
        return (package/(name+'.c')).read_text()
    resident_windows = [(name, image['load'], original, links.region.ext.dispatch_keys(
        (package/(name+'_dispatch.c')).read_text())) for name in resident]
    groups = defaultdict(list)
    for bank, raw, keys in copies:
        start = bank['runtime_start']
        groups[start-bank['source_start']].append((bank['id'], start, raw, keys))
    return dict(source_image_sha256=hashlib.sha256(original).hexdigest(), resident=plan_mapping(resident_windows, source),
                copies={str(delta):plan_mapping(windows, source) for delta, windows in sorted(groups.items())})


def main():
    from retain_private_dev_boot import DEFAULT_ROOT, PACKAGE, checked
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--entries', action='store_true', help='include absolute ARM candidates by verified slice')
    args = parser.parse_args()
    root = checked(DEFAULT_ROOT)
    package = checked(args.package, root)
    if package.parent != root or not PACKAGE.fullmatch(package.name):
        raise ValueError('direct prepared DevBoot package required')
    report = inspect(package)
    if not args.entries:
        for row in [report['resident'], *report['copies'].values()]:
            del row['selected']
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
