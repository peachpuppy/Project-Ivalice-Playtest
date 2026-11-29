"""Turn an IVALICE_DEV_TIME_SAMPLE run into a time budget (diagnostic only).

usage: time_sample_report.py PREFIX --exe EXE [--pdb-dir DIR] [--frames LO-HI]
                             [--folded OUT.txt] [--top N] [--regions-rows ROWS.c --rowcounts FILE ...]

PREFIX is the IVALICE_DEV_TIME_SAMPLE prefix of the run (files PREFIX.samples.bin,
.modules.txt, .meta.txt; see runtime/dev_time_sample.h). EXE is the exact executable that
ran; its PDB (same name, .pdb) must sit next to it or in --pdb-dir. Without a PDB only the
region / per-instruction public names and raw addresses are available.

What it prints (every number is a share of the samples of the game thread, and seconds =
share x wall time of the sampled part of the run):
  * the budget by bucket (rules in BUCKETS below; first matching rule wins), ranked;
  * self time by function (the innermost frame, inlined functions resolved);
  * inclusive time by function (every distinct function on the stack);
  * region code: samples per region function, and, with --regions-rows and --rowcounts,
    ns per guest instruction per region (instruction counts from a row-count file of the
    same route; an estimate, since the count build's schedule differs slightly).
--folded writes "frame;frame;...;leaf count" lines (root first) for flame graphs.

Symbols come from dbghelp.dll (Windows Kits debugger copy if present, else System32),
including inlined frames (SymQueryInlineTrace). Return addresses are looked up at
address-1 so that a call's own line and inline frames are used. Functions with no name of
their own (static helpers in object files compiled without debug information, such as the
out-of-line copies of runtime_arm.h helpers in the region shards) are named
"anon@RVA<-NEAREST" from the executable's own unwind table and nearest public symbol.
"""
import argparse
import bisect
import collections
import ctypes as ct
import ctypes.wintypes as wt
import re
import struct
import sys
from pathlib import Path

ap = argparse.ArgumentParser()
ap.add_argument('prefix')
ap.add_argument('--exe', required=True)
ap.add_argument('--pdb-dir')
ap.add_argument('--frames')
ap.add_argument('--folded')
ap.add_argument('--top', type=int, default=40)
ap.add_argument('--regions-rows')
ap.add_argument('--rowcounts', nargs='*', default=[])
ap.add_argument('--dump-anon', action='store_true', help='list anonymous functions with their RVA ranges')
ap.add_argument('--lines', nargs='*', default=[], help='print the hottest source lines of these functions (self samples)')
ap.add_argument('--footprint', action='store_true', help='code bytes of the functions that hold 50/80/90/99%% of guest-code self samples')
a = ap.parse_args()


# ---------------------------------------------------------------- input files
def read_samples(prefix):
    data = Path(prefix + '.samples.bin').read_bytes()
    assert data[:8] == b'IVTS0001', 'not a time-sample file'
    base, count, interval = struct.unpack_from('<QII', data, 8)
    off, out = 24, []
    for _ in range(count):
        frame, tag0, tag1, depth, flags = struct.unpack_from('<IBBBB', data, off)
        pcs = struct.unpack_from('<%dQ' % depth, data, off + 12)
        out.append((frame, tag0, tag1, flags, pcs))
        off += 12 + 8 * depth
    return base, interval, out


meta = dict(l.split('=', 1) for l in Path(a.prefix + '.meta.txt').read_text().split('\n') if '=' in l)
base, interval_us, samples = read_samples(a.prefix)
all_samples = len(samples)
modules = []
for line in Path(a.prefix + '.modules.txt').read_text(errors='replace').splitlines():
    b, s, p = line.split(' ', 2)
    modules.append((int(b, 16), int(s, 16), p))
modules.sort()
if a.frames:
    lo, hi = (int(x) for x in a.frames.split('-'))
    samples = [s for s in samples if lo <= s[0] <= hi]


# ---------------------------------------------------------------- exe unwind table
def read_pdata(path):
    raw = Path(path).read_bytes()
    pe = struct.unpack_from('<I', raw, 0x3C)[0]
    nsec, = struct.unpack_from('<H', raw, pe + 6)
    opt_size, = struct.unpack_from('<H', raw, pe + 20)
    opt = pe + 24
    exc_rva, exc_size = struct.unpack_from('<II', raw, opt + 112 + 3 * 8)
    sections = []
    for i in range(nsec):
        s = opt + opt_size + 40 * i
        vsize, va, rsize, rptr = struct.unpack_from('<IIII', raw, s + 8)
        sections.append((va, max(vsize, rsize), rptr))
    for va, size, ptr in sections:
        if va <= exc_rva < va + size:
            start = ptr + exc_rva - va
            break
    n = exc_size // 12
    flat = struct.unpack_from('<%dI' % (3 * n), raw, start)
    return list(flat[0::3]), list(flat[1::3])


pd_begin, pd_end = read_pdata(a.exe)


def pdata_func(rva):
    i = bisect.bisect_right(pd_begin, rva) - 1
    if i >= 0 and rva < pd_end[i]:
        return pd_begin[i], pd_end[i]
    return None


# ---------------------------------------------------------------- dbghelp
class SYMBOL_INFOW(ct.Structure):
    _fields_ = [('SizeOfStruct', wt.ULONG), ('TypeIndex', wt.ULONG), ('Reserved', ct.c_uint64 * 2),
                ('Index', wt.ULONG), ('Size', wt.ULONG), ('ModBase', ct.c_uint64), ('Flags', wt.ULONG),
                ('Value', ct.c_uint64), ('Address', ct.c_uint64), ('Register', wt.ULONG), ('Scope', wt.ULONG),
                ('Tag', wt.ULONG), ('NameLen', wt.ULONG), ('MaxNameLen', wt.ULONG), ('Name', wt.WCHAR * 1024)]


kit = Path('C:/Program Files (x86)/Windows Kits/10/Debuggers/x64/dbghelp.dll')
dbg = ct.WinDLL(str(kit) if kit.is_file() else 'dbghelp.dll')
H = ct.c_void_p(0x1D5A)  # any unique value: no live process is attached
dbg.SymSetOptions(0x2 | 0x4 | 0x200 | 0x10000)  # UNDNAME, DEFERRED_LOADS, FAIL_CRITICAL_ERRORS, AUTO_PUBLICS
search = a.pdb_dir or str(Path(a.exe).parent)
assert dbg.SymInitializeW(H, ct.c_wchar_p(search), False), 'SymInitialize failed'
dbg.SymLoadModuleExW.restype = ct.c_uint64
dbg.SymLoadModuleExW.argtypes = [ct.c_void_p, ct.c_void_p, ct.c_wchar_p, ct.c_wchar_p, ct.c_uint64, wt.DWORD, ct.c_void_p, wt.DWORD]
exe_size = int(meta['exe_size'])
assert dbg.SymLoadModuleExW(H, None, str(Path(a.exe).resolve()), None, base, exe_size, None, 0), 'exe symbols'
for mb, ms, mp in modules:
    if mb != base and Path(mp).is_file():
        dbg.SymLoadModuleExW(H, None, mp, None, mb, ms, None, 0)
dbg.SymFromAddrW.argtypes = [ct.c_void_p, ct.c_uint64, ct.POINTER(ct.c_uint64), ct.POINTER(SYMBOL_INFOW)]
dbg.SymAddrIncludeInlineTrace.restype = wt.DWORD
dbg.SymAddrIncludeInlineTrace.argtypes = [ct.c_void_p, ct.c_uint64]
dbg.SymQueryInlineTrace.argtypes = [ct.c_void_p, ct.c_uint64, wt.DWORD, ct.c_uint64, ct.c_uint64, ct.POINTER(wt.DWORD), ct.POINTER(wt.DWORD)]
dbg.SymFromInlineContextW.argtypes = [ct.c_void_p, ct.c_uint64, wt.ULONG, ct.POINTER(ct.c_uint64), ct.POINTER(SYMBOL_INFOW)]
SYMFLAG_PUBLIC_CODE = 0x400000


def symbol(addr, inline_ctx=None):
    s = SYMBOL_INFOW()
    s.SizeOfStruct = 88  # sizeof(SYMBOL_INFOW) with a one-character name (x64)
    s.MaxNameLen = 1024
    disp = ct.c_uint64(0)
    ok = dbg.SymFromAddrW(H, addr, ct.byref(disp), ct.byref(s)) if inline_ctx is None else \
        dbg.SymFromInlineContextW(H, addr, inline_ctx, ct.byref(disp), ct.byref(s))
    if not ok:
        return None
    return s.Name, s.Address, s.Flags


def module_of(addr):
    i = bisect.bisect_right([m[0] for m in modules], addr) - 1
    if i >= 0 and addr < modules[i][0] + modules[i][1]:
        return modules[i]
    return None


cache = {}


def resolve(addr, is_return):
    """Frames for one address, outermost first: [physical function, inlined..., innermost]."""
    look = addr - 1 if is_return else addr
    key = look
    if key in cache:
        return cache[key]
    names = []
    m = module_of(look)
    if m and m[0] == base:
        rva = look - base
        sym = symbol(look)
        fn = pdata_func(rva)
        if sym is None:
            name = 'anon@%x' % (fn[0] if fn else rva)
        else:
            name, saddr, flags = sym
            if fn and saddr - base != fn[0]:
                name = 'anon@%x<-%s' % (fn[0], name)
        names.append(name)
        n = dbg.SymAddrIncludeInlineTrace(H, look)
        if n:
            ctx, idx = wt.DWORD(0), wt.DWORD(0)
            if dbg.SymQueryInlineTrace(H, look, 0, look, look, ct.byref(ctx), ct.byref(idx)):
                inl = []
                for i in range(n):
                    s = symbol(look, ctx.value + i)
                    if s:
                        inl.append(s[0])
                # dbghelp lists the innermost inlined frame first
                names.extend(reversed(inl))
    elif m:
        sym = symbol(look)
        names.append('%s!%s' % (Path(m[2]).name, sym[0] if sym else '?'))
    else:
        names.append('?%x' % look)
    cache[key] = names
    return names


# ---------------------------------------------------------------- stacks
stacks = []  # (names root..leaf, sample)
for smp in samples:
    frames = [resolve(pc, i > 0) for i, pc in enumerate(smp[4])]  # leaf first
    names = []
    for fr in reversed(frames):  # root first
        names.extend(fr)
    stacks.append((names, smp))

n = len(stacks)
wall = float(meta['wall_seconds'])
stopped = float(meta['stopped_seconds'])
sec_per = wall / max(1, all_samples)  # seconds represented by one sample (whole run)


def pct(k):
    return 100.0 * k / max(1, n)


print('samples=%d (of %s) interval_us=%d wall=%.3f s, game thread stopped by sampler %.3f s (%.2f%%), '
      'mean stop %s us, truncated=%s, thread_cpu=%s s, process_cpu=%s s' % (
          n, meta['records'], interval_us, wall, stopped, 100 * stopped / wall, meta['stopped_mean_us'], meta['truncated'],
          meta['thread_cpu_seconds'], meta['process_cpu_seconds']))
print('seconds per sample = %.6f' % sec_per)

# ---------------------------------------------------------------- buckets
REGION = re.compile(r'^regions_cpu([01])_(\d+)$')
PERINSN = re.compile(r'^(authored_cpu([01])_|copy_cpu0_|wram_cpu1_)')


def is_region(name):
    return REGION.match(name) is not None


def guest_kind(name):
    m = REGION.match(name)
    if m:
        return 'region%s' % ('9' if m.group(1) == '0' else '7')
    if name.startswith(('authored_cpu0_', 'copy_cpu0_')):
        return 'insn9'
    if name.startswith(('authored_cpu1_', 'wram_cpu1_')):
        return 'insn7'
    return None


def base_name(x):
    """'anon@RVA<-name' (a separate unwind range of a function, or an unnamed static
    function after `name`) -> name; everything else unchanged."""
    return x.split('<-', 1)[1] if x.startswith('anon@') and '<-' in x else x


WAIT = ('Semaphore_Wait', 'condition_variable::wait', 'Cnd_wait', 'SleepConditionVariable', 'WaitForSingleObject',
        'ZwWaitFor', 'NtWaitFor', 'Sleep')
GEOMETRY = ('dev_geometry_time', 'dev_geometry_write', 'melonDS::GPU3D::Write', 'melonDS::GPU3D::CmdFIFOWrite',
            'melonDS::GPU3D::WriteToGXFIFO', 'melonDS::GPU3D::ExecuteCommand', 'melonDS::GPU3D::Run',
            'melonDS::GPU3D::SubmitPolygon', 'melonDS::GPU3D::Read', 'dev_geometry_read')
VIDEO2D = ('nds_gpu2d_render_scanline', 'nds_gpu2d_vblank', 'latch_line', 'submit_line', 'drain_pool',
           'render_engine_line', 'melonDS::GPU3D::VBlank', 'melonDS::GPU3D::VCount', 'capture_visible')
STORES = ('write_bus', 'bus_fast_write', 'write_bus_core', 'bus_write_u8_slow', 'bus_write_u16_slow', 'bus_write_u32_slow',
          'ivalice_bus_fast_store', 'bus_fast_store', 'ivalice_bus_store_watched')  # last two: slow-frames runtime
LOADS = ('read_bus', 'bus_fast_read', 'read_bus_core', 'bus_read_u8_slow', 'bus_read_u16_slow', 'bus_read_u32_slow',
         'dev_mods_read', 'bus_fast_load_at')
BOUNDARY = ('ivalice_block_continue', 'ivalice_block_leave', 'rb_continue', 'runtime_insn_slow', 'ivalice_lean_pre')
CHAIN = ('rb_chain', 'dev_chain_probe', 'dev_chain_decide', 'rb_chain_lean_facts', 'dev_chain_slot',
         'dev_chain_find', 'dev_chain_insert', 'dev_chain_set_of', 'dev_chain_slot_is')  # last four: slow-frames-2 memo
SELECT = ('gen_select', 'dev_native_select_indexed', 'dev_native_select', 'valid_bytes', 'rb_block_row', 'block_row',
          'rb_enter', 'dev_region_runnable', 'rb_hook_addr', 'rb_validate', 'rb_validate_row', 'tight_publish',
          'rb_lean_arm', 'dev_cpu_bank', 'rb_turn_entry', 'rb_enter_runnable')  # last two: slow-frames turn entry
NATIVE = (('native_card_exact', 'native card step'), ('native_card_drain', 'native card step'),
          ('dev_native_card_step', 'native card step'), ('native_search_tp_turn', 'native search / touch wait'),
          ('native_mi_turn', 'native MI copy/fill'), ('native_poll_turn', 'native poll step (GX/RAM waits)'),
          ('native_adpcm_turn', 'native ADPCM'), ('native_scan_turn', 'native scan'), ('run_dma', 'DMA transfers'),
          ('enter_irq', 'IRQ entry / return'), ('return_irq', 'IRQ entry / return'),
          ('slice_halt_hop', 'halted-CPU hops'), ('halt7_turn', 'halted-ARM7 skip decision'))


def classify(names, active):
    """Budget bucket of one stack (names root..leaf). Order matters: waits, then device
    work wherever it is called from (a guest store to a GX register runs the geometry
    engine inside the store), then guest code, then the scheduler."""
    bn = [base_name(x) for x in names]
    joined = ';'.join(bn)
    if any(w in x for x in bn for w in WAIT):
        if 'melonDS::GPU3D::VCount144' in bn:
            return 'wait: 3D render thread, whole frame (VCount144)'
        if 'melonDS::SoftRenderer::GetLine' in bn or 'melonDS::GPU3D::GetLine' in bn:
            return 'wait: 3D render thread, next line (GetLine)'
        if 'dev_geometry_line_fetch' in joined or 'finished_row' in joined:
            # IVALICE_DEV_3D_ROWS: a 2D line job (here: helped by the game thread at a
            # drain) waiting for its 3D row.
            return 'wait: 3D render thread, deferred row (2D job at a drain)'
        if 'drain_pool' in bn:
            return 'wait: 2D line pool'
        return 'wait: other (' + next(x for x in bn if any(w in x for w in WAIT)) + ')'
    if any(g in joined for g in GEOMETRY):
        return 'video: 3D geometry engine (GX commands)'
    if 'melonDS::SoftRenderer::GetLine' in bn or 'melonDS::GPU3D::GetLine' in bn:
        return 'video: 3D line copy (GetLine)'
    if any(v in bn for v in VIDEO2D):
        return 'video: 2D scanline render + compose (game thread)'
    if 'dev_video_time' in bn:
        return 'video: other timing'
    if 'dev_audio_time' in bn or 'nds_tick_spu' in bn:
        return 'audio mixing (SPU)'
    if 'advance_devices' in bn:
        return 'devices: timers, raster, RTC, WiFi, math, ...'
    gi = None
    for i in range(len(bn) - 1, -1, -1):
        if guest_kind(bn[i]):
            gi = i
            break
    if gi is not None:
        kind = guest_kind(bn[gi])
        kind = {'region9': 'ARM9 region', 'region7': 'ARM7 region', 'insn9': 'ARM9 per-instruction',
                'insn7': 'ARM7 per-instruction'}[kind]
        rest = bn[gi + 1:]
        if not rest:
            return kind + ': code itself'
        if any(x in STORES for x in rest):
            return kind + ': stores via bus'
        if any(x in LOADS for x in rest):
            return kind + ': loads via bus'
        if any(x in BOUNDARY for x in rest):
            return kind + ': full boundary / leave calls'
        return kind + ': other runtime calls (' + rest[0] + ')'
    if any(x in CHAIN for x in bn):
        return 'scheduler: region chain hop'
    for key, label in NATIVE:
        if key in bn:
            return label
    if any(x in SELECT for x in bn):
        return 'scheduler: turn row selection / region entry'
    if any(x in bn for x in ('run_one_body', 'run_one', 'slice_run_body', 'slice_run', 'slice_more', 'slice_now',
                             'dev_native_slice_more', 'dev_native_slice_video_edge', 'dev_geometry_stalled',
                             'ivalice_ipc_irq_line', 'ivalice_ipc_validate', 'require')):
        return 'scheduler: turn + slice loop (run_one_body etc.)'
    if 'dev_boot_run' in bn:
        return 'main loop (replay input, frame tools)'
    return 'other: ' + bn[-1]


budget = collections.Counter()
detail = collections.Counter()
for names, smp in stacks:
    b = classify(names, smp[1])
    budget[b] += 1

print('\n== Budget by bucket (share of game-thread samples; seconds = share x wall) ==')
for b, k in budget.most_common(a.top * 2):
    print('%6.2f%% %8.3f s  %s' % (pct(k), k * sec_per, b))

# ---------------------------------------------------------------- self / inclusive
selfc = collections.Counter(names[-1] for names, _ in stacks)
inc = collections.Counter()
for names, _ in stacks:
    for x in set(names):
        inc[x] += 1
print('\n== Self time (innermost function) ==')
for f, k in selfc.most_common(a.top):
    print('%6.2f%% %8.3f s  %s' % (pct(k), k * sec_per, f))
print('\n== Inclusive time (non-guest functions) ==')
shown = 0
for f, k in inc.most_common():
    if guest_kind(f):
        continue
    print('%6.2f%% %8.3f s  %s' % (pct(k), k * sec_per, f))
    shown += 1
    if shown >= a.top:
        break

# ---------------------------------------------------------------- regions
reg = collections.Counter()
reg_self = collections.Counter()
for names, _ in stacks:
    rs = [x for x in names if is_region(x)]
    if rs:
        reg[rs[-1]] += 1
        if names[-1] == rs[-1]:
            reg_self[rs[-1]] += 1
print('\n== Region functions (inclusive of their callees; self = the function body only) ==')
counts = {}
if a.regions_rows and a.rowcounts:
    rows = collections.defaultdict(list)
    for m in re.finditer(r'\{0x([0-9A-F]+)u, (\d)u, (regions_cpu[01]_\d+), 0\}', Path(a.regions_rows).read_text()):
        rows[m.group(3)].append((int(m.group(1), 16), int(m.group(2))))
    rc = collections.Counter()
    cpu = '1' if 'cpu1' in Path(a.regions_rows).name else '0'
    for path in a.rowcounts:
        for line in Path(path).read_text().splitlines():
            f = line.split()
            if len(f) == 9 and f[0] == cpu:
                rc[(int(f[1], 16), int(f[2]))] += int(f[3])
    for fn, rr in rows.items():
        counts[fn] = sum(rc.get(r, 0) for r in set(rr))
for f, k in reg.most_common(a.top):
    extra = ''
    if f in counts and counts[f]:
        extra = '  insns=%d  ns/insn incl=%.2f self=%.2f' % (counts[f], 1e9 * k * sec_per / counts[f],
                                                            1e9 * reg_self[f] * sec_per / counts[f])
    print('%6.2f%% %8.3f s  self %6.2f%%  %s%s' % (pct(k), k * sec_per, pct(reg_self[f]), f, extra))
if counts:
    tot_i = sum(counts.values())
    tot_s = sum(k for f, k in reg.items() if f in counts)  # regions of the row file's CPU only
    tot_self = sum(k for f, k in reg_self.items() if f in counts)
    print('all regions of this CPU: insns=%d (row-count file) time incl=%.3f s self=%.3f s -> %.2f / %.2f ns per instruction' % (
        tot_i, tot_s * sec_per, tot_self * sec_per, 1e9 * tot_s * sec_per / max(1, tot_i), 1e9 * tot_self * sec_per / max(1, tot_i)))

if a.dump_anon:
    anon = collections.Counter(x for names, _ in stacks for x in set(names) if x.startswith('anon@'))
    print('\n== Anonymous functions ==')
    for f, k in anon.most_common(a.top):
        r = int(f[5:].split('<')[0], 16)
        fn = pdata_func(r)
        print('%6.2f%%  %s  rva %x-%x (%d bytes)' % (pct(k), f, fn[0], fn[1], fn[1] - fn[0]) if fn else f)

if a.folded:
    fold = collections.Counter(';'.join(names) for names, _ in stacks)
    with open(a.folded, 'w') as out:
        for k, v in fold.most_common():
            out.write('%s %d\n' % (k, v))


class IMAGEHLP_LINEW64(ct.Structure):
    _fields_ = [('SizeOfStruct', wt.DWORD), ('Key', ct.c_void_p), ('LineNumber', wt.DWORD), ('FileName', ct.c_wchar_p),
                ('Address', ct.c_uint64)]


dbg.SymGetLineFromAddrW64.argtypes = [ct.c_void_p, ct.c_uint64, ct.POINTER(wt.DWORD), ct.POINTER(IMAGEHLP_LINEW64)]
dbg.SymGetLineFromInlineContextW.argtypes = [ct.c_void_p, ct.c_uint64, wt.ULONG, ct.c_uint64, ct.POINTER(wt.DWORD),
                                             ct.POINTER(IMAGEHLP_LINEW64)]
for want in a.lines:
    lines = collections.Counter()
    tot = 0
    for names, smp in stacks:
        if base_name(names[-1]) != want:
            continue
        addr = smp[4][0]
        ln = IMAGEHLP_LINEW64()
        ln.SizeOfStruct = ct.sizeof(IMAGEHLP_LINEW64)
        d = wt.DWORD(0)
        ok = dbg.SymGetLineFromAddrW64(H, addr, ct.byref(d), ct.byref(ln))
        # prefer the innermost inline frame's line when there is one
        n_in = dbg.SymAddrIncludeInlineTrace(H, addr)
        if n_in:
            c0, i0 = wt.DWORD(0), wt.DWORD(0)
            if dbg.SymQueryInlineTrace(H, addr, 0, addr, addr, ct.byref(c0), ct.byref(i0)):
                l2 = IMAGEHLP_LINEW64()
                l2.SizeOfStruct = ct.sizeof(IMAGEHLP_LINEW64)
                if dbg.SymGetLineFromInlineContextW(H, addr, c0.value, 0, ct.byref(d), ct.byref(l2)):
                    ln, ok = l2, True
        key = '%s:%d' % (Path(ln.FileName).name, ln.LineNumber) if ok else '?'
        lines[key] += 1
        tot += 1
    print('\n== Hottest lines of %s (%d self samples, %.3f s) ==' % (want, tot, tot * sec_per))
    for k, v in lines.most_common(25):
        print('%6.2f%% %7.3f s  %s' % (pct(v), v * sec_per, k))

if a.footprint:
    per = collections.Counter()
    for names, smp in stacks:
        if guest_kind(base_name(names[-1])):
            fn = pdata_func(smp[4][0] - base)
            if fn:
                per[fn] += 1
    tot = sum(per.values())
    acc = size = 0
    marks = [0.5, 0.8, 0.9, 0.99]
    print('\n== Guest-code footprint (code bytes of the unwind ranges holding the self samples) ==')
    for count, ((b, e), k) in enumerate(per.most_common(), 1):
        acc += k
        size += e - b
        while marks and acc >= marks[0] * tot:
            print('%3d%% of %d guest self samples in %d ranges, %.0f KiB of code' % (100 * marks[0], tot, count, size / 1024))
            marks.pop(0)
    print('all sampled guest ranges: %d, %.0f KiB' % (len(per), sum(e - b for b, e in per) / 1024))
