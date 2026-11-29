"""Static guest-function discovery for differential tests and the function inventory.

How functions are found (plain language):
  1. Call targets. Every ARM `BL`/`BLX` word and every Thumb `BL`/`BLX` pair in
     the image names the start of a function. A call site only counts when the
     translator's entry list also has an instruction there in the same mode, so
     data that merely looks like a call is ignored.
  2. Prologues. An instruction that saves the return address on the stack
     (ARM `stmdb sp!, {..., lr}`, Thumb `push {..., lr}`) and starts a run of
     translated code is treated as a function start even if no direct call
     reaches it (callbacks and tables).
  3. Each start is then followed instruction by instruction through its
     branches until every path returns, leaves, or calls out. That gives the
     function's instructions, its size, and properties such as "makes calls" or
     "uses a jump table".
Nothing here executes guest code; it only decodes words.
"""
import re
import struct


def load_entries(toml_path):
    """{(addr, thumb): size} from a translator config (production entry list)."""
    text = open(str(toml_path), 'r', encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'\[\[entry_point\]\]\s*addr=(\d+)\s*mode="(arm|thumb)"\s*name="[^"]*"\s*size=(\d+)', text):
        out[(int(m[1]), m[2] == 'thumb')] = int(m[3])
    return out


def sext(value, bits):
    value &= (1 << bits) - 1
    return value - (1 << bits) if value & (1 << (bits - 1)) else value


class Image:
    def __init__(self, data, base):
        self.data, self.base = data, base

    def has(self, addr, size):
        return self.base <= addr and addr + size <= self.base + len(self.data)

    def u32(self, addr):
        return struct.unpack_from('<I', self.data, addr - self.base)[0]

    def u16(self, addr):
        return struct.unpack_from('<H', self.data, addr - self.base)[0]


# Each decoder returns (size, kind, targets, falls) where kind is one of
# 'plain', 'branch', 'call', 'call_indirect', 'return', 'indirect', 'swi',
# 'coproc', 'psr'. `targets` holds (address, thumb) pairs.

def arm_flow(img, a):
    w = img.u32(a)
    cond = w >> 28
    conditional = cond != 14
    if cond == 15:
        if (w & 0x0E000000) == 0x0A000000:
            t = a + 8 + (sext(w, 24) << 2) + ((w >> 23) & 2)
            return 4, 'call', [(t, True)], True
        return 4, 'plain', [], True
    if (w & 0x0E000000) == 0x0A000000:
        t = a + 8 + (sext(w, 24) << 2)
        if w & (1 << 24):
            return 4, 'call', [(t, False)], True
        return 4, 'branch', [(t, False)], conditional
    if (w & 0x0FFFFFF0) == 0x012FFF10:
        return 4, 'return' if (w & 15) == 14 else 'indirect', [], conditional
    if (w & 0x0FFFFFF0) == 0x012FFF30:
        return 4, 'call_indirect', [], True
    if (w & 0x0E108000) == 0x08108000:
        return 4, 'return' if ((w >> 16) & 15) == 13 else 'indirect', [], conditional
    if (w & 0x0C10F000) == 0x0410F000:
        pop = ((w >> 16) & 15) == 13 and not (w & (1 << 24))
        return 4, 'return' if pop else 'indirect', [], conditional
    if (w & 0x0F000000) == 0x0F000000:
        return 4, 'swi', [], True
    if (w & 0x0F000000) == 0x0E000000 or (w & 0x0E000000) == 0x0C000000:
        return 4, 'coproc', [], True
    if (w & 0x0FB00FFF) == 0x010F0000 or (w & 0x0FB0FFF0) == 0x0120F000 or (w & 0x0FB0F000) == 0x0320F000:
        return 4, 'psr', [], True
    top = (w >> 25) & 7
    if top in (0, 1) and ((w >> 12) & 15) == 15:
        is_mul_or_extra = top == 0 and (w & 0x90) == 0x90
        opcode = (w >> 21) & 15
        is_test = 8 <= opcode <= 11
        if not is_mul_or_extra and not is_test:
            if (w & 0x0FFFFFFF) == 0x01A0F00E:
                return 4, 'return', [], conditional
            return 4, 'indirect', [], conditional
    return 4, 'plain', [], True


def thumb_flow(img, a):
    h = img.u16(a)
    if h == 0x4770 or (h & 0xFF87) == 0x4700:
        return 2, 'return' if ((h >> 3) & 15) == 14 else 'indirect', [], False
    if (h & 0xFF87) == 0x4780:
        return 2, 'call_indirect', [], True
    if (h & 0xFF00) == 0xBD00:
        return 2, 'return', [], False
    if (h & 0xF000) == 0xD000:
        cond = (h >> 8) & 15
        if cond == 15:
            return 2, 'swi', [], True
        if cond == 14:
            return 2, 'plain', [], True
        return 2, 'branch', [(a + 4 + sext(h, 8) * 2, True)], True
    if (h & 0xF800) == 0xE000:
        return 2, 'branch', [(a + 4 + sext(h, 11) * 2, True)], False
    if (h & 0xF800) == 0xF000 and img.has(a + 2, 2):
        s = img.u16(a + 2)
        hi = sext(h, 11) << 12
        if (s & 0xF800) == 0xF800:
            return 4, 'call', [(a + 4 + hi + ((s & 0x7ff) << 1), True)], True
        if (s & 0xF801) == 0xE800:
            return 4, 'call', [((a + 4 + hi + ((s & 0x7ff) << 1)) & ~3, False)], True
    if (h & 0xFD00) == 0x4400 or (h & 0xFF00) == 0x4600:
        rd = ((h >> 4) & 8) | (h & 7)
        if rd == 15 and (h & 0xFF00) in (0x4400, 0x4600):
            return 2, 'return' if h == 0x46F7 else 'indirect', [], False
    return 2, 'plain', [], True


def call_targets(img, entries, unvalidated=None):
    """Direct-call targets whose call site is a translated instruction.

    When `unvalidated` is a dict, unconditional ARM `BL` words in stretches the
    translator never decoded (no entry in either mode) are also collected
    there, as lower-confidence evidence for code that has no native coverage.
    """
    found = {}
    data = img.data
    for off in range(0, len(data) - 3, 4):
        a = img.base + off
        if (a, False) not in entries:
            if unvalidated is not None and (a, True) not in entries and (a + 2, True) not in entries:
                w = img.u32(a)
                if (w & 0xFF000000) == 0xEB000000:
                    t = a + 8 + (sext(w, 24) << 2)
                    if img.has(t, 4):
                        unvalidated[(t, False)] = unvalidated.get((t, False), 0) + 1
            continue
        size, kind, targets, _ = arm_flow(img, a)
        if kind == 'call':
            for t in targets:
                found.setdefault(t, 0)
                found[t] += 1
    for off in range(0, len(data) - 3, 2):
        a = img.base + off
        if (a, True) not in entries:
            continue
        h = img.u16(a)
        if (h & 0xF800) != 0xF000:
            continue
        size, kind, targets, _ = thumb_flow(img, a)
        if kind == 'call':
            for t in targets:
                found.setdefault(t, 0)
                found[t] += 1
    return {t: n for t, n in found.items() if img.has(t[0], 2 if t[1] else 4) and t in entries}


def prologue_starts(img, entries):
    out = set()
    for (a, thumb) in entries:
        if not img.has(a, 2 if thumb else 4):
            continue
        if thumb:
            if (img.u16(a) & 0xFF00) == 0xB500:
                out.add((a, True))
        elif (img.u32(a) & 0xFFFF4000) == 0xE92D4000:
            out.add((a, False))
    return out


def explore(img, start, thumb, starts, entries, limit=4096, follow_into=False):
    """follow_into: keep going into code that is also another function's start (shared
    tails). The inventory splits there; the differential tests must follow it,
    because the function really executes those instructions."""
    flow = thumb_flow if thumb else arm_flow
    seen, todo = {}, [start]
    props = {'calls': [], 'call_indirect': 0, 'returns': 0, 'indirect': 0, 'swi': 0, 'coproc': 0, 'psr': 0,
             'tail_exits': 0, 'falls_into': 0, 'mode_switch': 0, 'outside_image': 0, 'untranslated': 0}
    while todo:
        a = todo.pop()
        if a in seen:
            continue
        if a != start and (a, thumb) in starts:
            props['falls_into'] += 1
            if not follow_into:
                continue
        if not img.has(a, 2 if thumb else 4):
            props['outside_image'] += 1
            continue
        if len(seen) >= limit:
            props['too_large'] = 1
            break
        size, kind, targets, falls = flow(img, a)
        seen[a] = size
        for part in range(0, size, 2 if thumb else 4):
            if (a + part, thumb) not in entries:
                props['untranslated'] += 1
        if kind in ('return', 'indirect', 'swi', 'coproc', 'psr', 'call_indirect'):
            key = {'return': 'returns'}.get(kind, kind)
            props[key] += 1
        if kind == 'call':
            props['calls'] += [t for t in targets]
        if kind == 'branch':
            for t, tt in targets:
                if tt != thumb:
                    props['mode_switch'] += 1
                elif (t, tt) in starts and t != start:
                    props['tail_exits'] += 1
                    if follow_into:
                        todo.append(t)
                else:
                    todo.append(t)
        if falls:
            todo.append(a + size)
    instructions = sorted(seen)
    end = max(a + seen[a] for a in instructions) if instructions else start
    halves = []
    for a in instructions:
        halves += list(range(a, a + seen[a], 2 if thumb else 4))
    return instructions, halves, end, props


def classify(props):
    if props.get('too_large') or props['outside_image'] or props['mode_switch']:
        return 'unbounded'
    if props['untranslated']:
        return 'untranslated'
    if props['coproc'] or props['psr']:
        return 'system'
    if props['indirect'] or props['call_indirect']:
        return 'indirect'
    if props['calls'] or props['swi'] or props['tail_exits'] or props['falls_into']:
        return 'calls'
    if not props['returns']:
        return 'no_return'
    return 'leaf'


def discover(data, base, entries, extra_starts=(), include_unvalidated=False, follow_into=False):
    img = Image(data, base)
    unvalidated = {} if include_unvalidated else None
    calls = call_targets(img, entries, unvalidated)
    starts = set(calls) | prologue_starts(img, entries) | set(extra_starts)
    weak = set(unvalidated or ()) - starts
    starts |= weak
    out = []
    for (a, thumb) in sorted(starts):
        instructions, halves, end, props = explore(img, a, thumb, starts, entries, follow_into=follow_into)
        ncalls = len(props['calls'])
        props['calls'] = ncalls
        evidence = 'call_target' if (a, thumb) in calls else 'unvalidated_call_target' if (a, thumb) in weak else 'prologue'
        out.append({'start': a, 'end': end, 'thumb': thumb, 'size': end - a, 'instruction_count': len(instructions),
                    'instructions': halves, 'evidence': evidence,
                    'call_sites': calls.get((a, thumb), 0), 'class': classify(props), 'props': props})
    return out


def executed_extent(data, base, entries, function, starts):
    """Instructions a selected function can really execute, following shared tails."""
    img = Image(data, base)
    instructions, halves, end, props = explore(img, function['start'], function['thumb'], starts, entries,
                                               follow_into=True)
    return halves, end, props['untranslated']


def select(found, kind, limit, extra=()):
    """Deterministic, evenly spread sample across the image, plus named extras."""
    extra = set(extra)
    groups = {'all': ('leaf', 'calls'), 'any': ('leaf', 'calls', 'indirect')}
    pool = [f for f in found if f['class'] in groups.get(kind, (kind,))]
    if limit and len(pool) > limit:
        step = len(pool) / float(limit)
        pool = [pool[int(i * step)] for i in range(limit)]
    have = {f['start'] for f in pool}
    for f in found:
        if f['start'] in extra and f['start'] not in have and f['class'] not in ('untranslated', 'unbounded'):
            pool.append(f)
            have.add(f['start'])
    return pool


DISPATCH_ROW = re.compile(r'^\s*\{0x([0-9A-Fa-f]+)u,\s*([01])u,\s*(\w+),')


def bank_header(toml_path):
    head = open(str(toml_path), 'r', encoding='utf-8').read(4096)
    load = int(re.search(r'load_address=(\d+)', head)[1])
    size = int(re.search(r'size=(\d+)', head)[1])
    cpu = re.search(r'cpu="(\w+)"', head)
    return load, size, cpu[1] if cpu else None


def load_dispatch(dispatch_path):
    """[(addr, thumb, function name)] from a generated *_dispatch.c file."""
    rows = []
    with open(str(dispatch_path), 'r', encoding='utf-8') as src:
        for line in src:
            m = DISPATCH_ROW.match(line)
            if m:
                rows.append((int(m[1], 16), m[2] == '1', m[3]))
    return rows


def resident_banks(package, cpu_prefix='cpu0', base=0x02000000, image_size=None):
    """Banks whose source is the resident image at its own address, authored bank first."""
    from pathlib import Path
    package = Path(package)
    names = ['authored_' + cpu_prefix]
    copies = sorted(package.glob('copy_%s_*.toml' % cpu_prefix), key=lambda p: int(p.stem.rsplit('_', 1)[1]))
    for toml in copies:
        load, size, _ = bank_header(toml)
        if load == base and (image_size is None or size == image_size):
            names.append(toml.stem)
    return names


def resident_entries(package, image_size, cpu_prefix='cpu0', base=0x02000000):
    """{(addr, thumb): (bank, function)} over every resident bank; first bank wins."""
    from pathlib import Path
    package = Path(package)
    out = {}
    for bank in resident_banks(package, cpu_prefix, base, image_size):
        for addr, thumb, fn in load_dispatch(package / (bank + '_dispatch.c')):
            if base <= addr < base + image_size:
                out.setdefault((addr, thumb), (bank, fn))
    return out
