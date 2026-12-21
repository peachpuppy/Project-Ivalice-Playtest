"""Derive a private package whose ARM9 block table holds stitched region functions.

Stage 2 of docs/DESIGN_STAGED_NATIVE_ARCHITECTURE_01.md; design and safety
argument in docs/DESIGN_REGION_BLOCKS_01.md. Runtime: IVALICE_DEV_BLOCKS=fast.

No translator is run. The pinned translator's range finder stops at the first
unconditional branch (DESIGN_BLOCK_RUN_LOOP_01.md), so instead this tool builds
regions directly from the per-instruction functions the package already
compiles and byte-validates (authored_cpu0.c and the copy_cpu0_N banks):

* Which instructions: exact execution counts from IVALICE_DEV_ROW_COUNTS runs
  (one or more files). Each counted row is identified in the package's dispatch
  tables by address, mode and its validation record (address, size, dependency
  count and a hash of the expected bytes). Rows that match no or several
  functions are skipped and counted.
* Regions: executed instructions of the same bank and mode, grouped by address
  (a new region starts after a gap larger than --gap bytes or at --max-rows).
  Regions are taken by execution weight until --coverage of all counted ARM9
  instructions is reached. Region address spans never overlap (heavier wins), so
  the runtime's block table has each region's rows contiguous.
* Code: for every instruction, exactly the statements its per-instruction
  function can execute (its label up to each ``if (runtime_unwinding()) return;``;
  after such a check the flag is always set in per-instruction mode, so nothing
  later runs). The statements are copied verbatim inside their own ``{ }`` scope.
  Each such check becomes ``if (runtime_unwinding() && !ivalice_block_continue())
  return;`` followed by a jump: to the target's label when the instruction set
  R15 to a constant just before the check, cannot have changed mode and the
  target is in the region; otherwise to the region's dispatch ``switch`` on
  (R15 | Thumb bit), whose default calls ``ivalice_block_leave()`` and returns.
  A path that falls off the end of a copied instruction stops the program.

--lean (stage 2b, step 1; runtime/dev_region_lean.h): the same regions, with the
two runtime calls of every instruction boundary made inline. In each copied
instruction ``if (g_insn_hook_armed) runtime_insn_slow();`` becomes
``... ivalice_lean_pre();`` and the continue check calls ``ivalice_lean_continue()``.
Both helpers do exactly what the call they replace does whenever the runtime has
published (IVALICE_DEV_BLOCKS=lean) that its rare work cannot happen, and make the
original call otherwise. An instruction keeps ``ivalice_block_continue()`` when its
statements call anything outside LEAN_CALLS or write the CPSR other than its T or
Q bit (mode, I bit: the runtime's fast-path promise does not cover them). The
header is pasted into every shard, so the generated files need no include path.

--tight (stage 2b, step 2; implies --lean; docs/DEV_LOG_STAGE2B_TIGHT_20261125.md):
the lean regions with cheaper inline work per instruction. The prologue
``if (runtime_should_yield()) return; ++g_insn_count[..]; if (g_insn_hook_armed)
runtime_insn_slow();`` (and the ``nds_code_numc`` line after it) becomes one test of a
step bound the runtime publishes, ``ivalice_tight_pre``, with the original statements
on its slow branch; ``runtime_tick(T);`` followed by a lean continue becomes
``ivalice_tight_continue(T)``, with ``runtime_tick(T)`` and the full continue on its slow
branch. Instructions whose statements do not have the expected shape keep the lean
form. The fast branches do exactly what the statements they replace do, whenever the
runtime's published state promises it (runtime/dev_region_lean.h).

--tight2 (stage 2b, step 3; implies --tight; docs/DEV_LOG_STAGE2B_STEP3_20261125.md): the
tight regions with exact rewrites in the copied statements. (1) Guest loads call the inline
RAM path of runtime/dev_region_lean.h (``ivalice_bus_read32`` etc.), which serves a load from
the runtime's bus fast-path page table with exactly the effects of read_bus, and otherwise
calls ``bus_read_u32_slow`` etc.; guest stores call ``bus_write_u32_slow`` etc. directly. That
is the call the translator's inline ``bus_*`` always ends in, since the dev boot never gives
its fast windows data (checked at setup). (2) The dev boot's
constant timing helpers (``runtime_mem_cycles`` under NDS_PROFILE_MEM_TIMING, the refill
helpers and ``arm7_cycle_combine``) become the header functions the runtime defines them
with, so the value is the same by construction and the compiler can fold it.

--tight4 (slow frames; implies --tight2; docs/DEV_LOG_SLOW_FRAMES_20261126.md): the tight2
regions with the RAM store made inline where an instruction has exactly one store (STR,
STRH, STRB): its ``bus_write_u32_slow`` etc. becomes ``ivalice_bus_write32`` etc. of
runtime/dev_region_lean.h, which serves a store to a page the bus fast path remembers with
exactly the effects of the runtime's store path (last_bus_*, slice writes, the bytes, write
generations, the code-write watch, the count) and otherwise makes the original call.
Instructions with several stores (STM, PUSH) keep the calls: inlining every store made the
region functions so large that MSVC's code for ALU-heavy regions got slower (stage 2b
step 3).

--cold (region code; may be combined with any --tight* option; docs/DEV_LOG_REGION_CODE_20261126.md):
the slow branches of the tight prologue and the tight boundary move out of line. The
prologue's slow branch ``{ if (runtime_should_yield()) return; ++g_insn_count[..]; if
(g_insn_hook_armed) runtime_insn_slow(); _code = nds_code_numc(pc, k); }`` becomes one call
of ``ivalice_cold_pre(pc, k)`` (runtime/dev_region_lean.h: the same four statements in the
same order; it reports "return" in bit 32 of its value), and the boundary's slow branch
``{ runtime_tick(t); if (runtime_unwinding() && !ivalice_block_continue()) return; }``
becomes ``ivalice_cold_continue(t)`` (the same statements; 0 means return). Same statements,
same order, so the guest sees nothing; only the host code of a region gets smaller (the slow
branches were copied, inline, into every instruction).

--merge-banks (speed-966; docs/DEV_LOG_SPEED_966_20261128.md): group rows by mode only instead of
by (bank, mode). Instructions found later live in extension banks (copy_cpu0_N), so one guest
function can have rows in two banks; by bank, the few extension rows became their own small
region whose span overlapped the big one and was dropped, leaving a hole: every pass through it
left the region and cost a scheduler turn (a 13-instruction search loop at 0x02092CB4 left and
re-entered its region on every iteration). Each row still carries the function and validation of
its own bank, and the runtime still validates every row on its own, so the copied statements and
the validity rule are the same; only the grouping changes. Two guards keep merged regions
runnable: a region also starts where a row's bytes differ from a contributing bank's memory
snapshot (BANK.bin; overlay areas where banks hold different code: such a region could only
validate in part, and a region runs only when all its rows validate), and rows of multi-row
bank functions are left out (regions keep copying single-instruction functions only).

--fill-holes (speed-966; alternative to --merge-banks): regions are chosen exactly as by default,
then every not-chosen row that lies strictly inside a chosen region's address span (same mode)
is added to that region, when its bank function holds only that instruction and no contributing
bank's snapshot disagrees about its bytes. Spans, region count and every other row stay as by
default; only the holes left by rows of other banks close.

--join-branches FAR (speed-966; with or without --fill-holes, not with --merge-banks): after the
regions are chosen, neighbouring chosen regions of one mode are joined into one region when a
constant branch of one targets a row of another, the joined run spans at most FAR bytes, holds at
most --join-rows rows (default 512) and no contributing bank's snapshot disagrees with its rows.
Alone it keeps the set of region rows; only boundaries go away, e.g. between a bytecode
interpreter's fetch/jump table and its handlers, which are more than --gap bytes apart. With
--fill-holes, a second fill pass then adds the not-chosen rows inside the joined spans (such as
interpreter handlers too cold in the counting runs to be chosen).

--flags (region code; with any --tight* option): the flag updaters ``arm_set_nz`` ...
``arm_set_nzcv_sbc`` in copied statements become ``ivalice_dev_set_nz`` ... of
runtime/dev_region_lean.h, force-inlined; the dev boot defines the arm_set_* functions as
calls of exactly these, so the flags are the same by construction (no call per flag-setting
instruction).

The runtime uses a region only after the ordinary selector has chosen, for every
one of its instructions, exactly the row its code was copied from (the
``verified`` table), and only while a code-write watch proves those bytes are
unchanged; see runtime/dev_region_blocks.inc.

The derived package sits next to the source package: a copy of its top-level
files plus regions_cpu0_NN.c and regions_cpu0_rows.c, with profile.cmake and
private_main.c switched from any milestone-1 block bank to the regions. Bank
files are copied unchanged, so the shared compiler mirror rebuilds only the new
files.

usage:
  prepare_region_blocks.py --package SRC --out NEW --counts FILE [--counts FILE ...]
                           [--coverage 0.98] [--gap 64] [--max-rows 256] [--lean | --tight | --tight2 | --tight4] [--cold] [--flags]
                           [--merge-banks | --fill-holes] [--join-branches FAR [--join-rows N]]
"""
import argparse
import hashlib
import json
from pathlib import Path
import os
import re
import shutil
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prepare_block_bank import CHECK, FUNC_START, LABEL, live_segments  # noqa: E402

CONTINUE = 'if (runtime_unwinding() && !ivalice_block_continue()) return;'
R15_CONST = re.compile(r'^\s*g_cpu\.R\[15\] = 0x([0-9A-F]{8})u;$')
MODE_CHANGE = re.compile(r'runtime_dispatch_with_exchange|runtime_msr_cpsr|runtime_exception_return|'
                         r'runtime_restore_cpsr_from_spsr|g_cpu\.cpsr\s*[|&^]?=(?!=)')
ROW = re.compile(r'^\s*\{0x([0-9A-F]{8})u, ([01])u, (\w+), &(g_validation_\w+)\},$')
VALIDATION = re.compile(r'^static const NdsStaticValidation (g_validation_\w+) = '
                        r'\{0x([0-9A-F]{8})u, (\d+)u, (g_validation_\w+_bytes), (\w+), (\d+)u\};$')
BYTES_START = re.compile(r'^static const uint8_t (g_validation_\w+_bytes)\[\] = \{$')
PREFIX = 'regions_cpu0'
SHARD_ROWS = 4000
HOOK_LINE = 'if (g_insn_hook_armed) runtime_insn_slow();'
LEAN_HOOK_LINE = 'if (g_insn_hook_armed) ivalice_lean_pre();'
LEAN_CONTINUE = 'if (runtime_unwinding() && !ivalice_lean_continue()) return;'
YIELD_LINE = 'if (runtime_should_yield()) return;'
COUNT_LINE = '++g_insn_count[g_nds_active];'
CYC_DECL = re.compile(r'^\s*uint32_t _cyc_[0-9A-F]{8} = \d+u;$')
CODE_DECL = re.compile(r'^\s*uint32_t (_code_[0-9A-F]{8}) = nds_code_numc\((0x[0-9A-F]{8}u), (NDS_ARM9_CODE_K\(0x[0-9A-F]{8}u, [01]\))\);$')
TICK = re.compile(r'^(\s*)runtime_tick\((.*)\);$')
TIGHT_CONTINUE = ('{ const uint32_t _tick = %s; if (!ivalice_tight_continue(_tick)) { runtime_tick(_tick); '
                  'if (runtime_unwinding() && !ivalice_block_continue()) return; } }')
# --tight2: call -> replacement (same arguments, same value; see runtime/dev_region_lean.h).
TIGHT2_CALLS = {'bus_read_u32': 'ivalice_bus_read32', 'bus_read_u16': 'ivalice_bus_read16', 'bus_read_u8': 'ivalice_bus_read8',
                'bus_write_u32': 'bus_write_u32_slow', 'bus_write_u16': 'bus_write_u16_slow',
                'bus_write_u8': 'bus_write_u8_slow', 'runtime_mem_cycles': 'ivalice_dev_mem_cycles',
                'arm9_refill_cycles': 'ivalice_dev_refill_cycles', 'arm7_refill_cycles': 'ivalice_dev_refill_cycles',
                'arm7_cycle_combine': 'ivalice_dev_arm7_combine'}
TIGHT2_CALL = re.compile(r'\b(%s)\(' % '|'.join(TIGHT2_CALLS))
# --tight4: the store call of an instruction with exactly one store -> the inline store.
TIGHT4_CALLS = {'bus_write_u32_slow': 'ivalice_bus_write32', 'bus_write_u16_slow': 'ivalice_bus_write16',
                'bus_write_u8_slow': 'ivalice_bus_write8'}
TIGHT4_CALL = re.compile(r'\b(%s)\(' % '|'.join(TIGHT4_CALLS))
# --cold: the tight prologue's and the tight boundary's slow branches -> out-of-line calls.
COLD_PRE = re.compile(r'^(\s*)else \{ if \(runtime_should_yield\(\)\) return; \+\+g_insn_count\[g_nds_active\]; '
                      r'if \(g_insn_hook_armed\) runtime_insn_slow\(\); (_code_[0-9A-F]{8}) = nds_code_numc\('
                      r'(0x[0-9A-F]{8}u), (NDS_ARM9_CODE_K\(0x[0-9A-F]{8}u, [01]\))\); \}$')
COLD_PRE_NEW = '%selse { const uint64_t _cold = ivalice_cold_pre(%s, %s); if (_cold >> 32) return; %s = (uint32_t)_cold; }'
COLD_CONTINUE_OLD = (' if (!ivalice_tight_continue(_tick)) { runtime_tick(_tick); '
                     'if (runtime_unwinding() && !ivalice_block_continue()) return; } }')
COLD_CONTINUE_NEW = ' if (!ivalice_tight_continue(_tick) && !ivalice_cold_continue(_tick)) return; }'
# --flags: the dev boot's out-of-line flag updaters -> the header's inline functions they call.
FLAG_CALLS = {'arm_set_nz': 'ivalice_dev_set_nz', 'arm_set_nzc_logic': 'ivalice_dev_set_nzc_logic',
              'arm_set_nzcv_add': 'ivalice_dev_set_nzcv_add', 'arm_set_nzcv_sub': 'ivalice_dev_set_nzcv_sub',
              'arm_set_nzcv_adc': 'ivalice_dev_set_nzcv_adc', 'arm_set_nzcv_sbc': 'ivalice_dev_set_nzcv_sbc'}
FLAG_PREFIX = os.path.commonprefix(list(FLAG_CALLS))
FLAG_CALL = re.compile(r'\b(%s)\(' % '|'.join(FLAG_CALLS))
LEAN_HEADER = Path(__file__).resolve().parents[1] / 'runtime' / 'dev_region_lean.h'
# Calls whose effects the lean boundary's promise covers (dev_region_blocks.inc,
# rb_lean_arm): pure helpers, timing, flags, and the bus (whose device paths
# clear the promise or request an exit in the runtime).
LEAN_CALLS = {'runtime_should_yield', 'runtime_insn_slow', 'nds_code_numc', 'NDS_ARM9_CODE_K', 'arm9_cycle_combine',
              'arm7_cycle_combine', 'runtime_mem_cycles', 'runtime_trace_event', 'runtime_tick', 'runtime_unwinding',
              'arm9_refill_cycles', 'arm7_refill_cycles', 'runtime_mul_cycles', 'runtime_clz', 'runtime_call_push_return',
              'arm_cond_passes_i', 'cpsr_n', 'cpsr_z', 'cpsr_c', 'cpsr_v', 'arm_set_nz', 'arm_set_nzc_logic',
              'arm_set_nzcv_add', 'arm_set_nzcv_sub', 'arm_set_nzcv_adc', 'arm_set_nzcv_sbc', 'arm_shift_lsl',
              'arm_shift_lsr', 'arm_shift_asr', 'arm_shift_ror', 'bus_read_u8', 'bus_read_u16', 'bus_read_u32',
              'bus_write_u8', 'bus_write_u16', 'bus_write_u32', 'memcpy', 'if', 'switch', 'while', 'for', 'return',
              'sizeof'}
CALL = re.compile(r'\b([A-Za-z_]\w*)\s*\(')
COMMENT = re.compile(r'/\*.*?\*/')
CPSR_WRITE = re.compile(r'g_cpu\.cpsr\s*[|&^]?=(?!=)')
CPSR_T_Q = re.compile(r'g_cpu\.cpsr (?:\|= CPSR_[TQ]_BIT|&= ~CPSR_T_BIT);')


def lean_safe(body):
    """True when the inline boundary may follow these statements (see LEAN_CALLS)."""
    for line in body:
        code = COMMENT.sub('', line) if '/*' in line else line
        if '(' in code and any(name not in LEAN_CALLS for name in CALL.findall(code)):
            return False
        if 'g_cpu.cpsr' in code and len(CPSR_WRITE.findall(code)) != len(CPSR_T_Q.findall(code)):
            return False
    return True


def tight2_rewrite(line, counts):
    """The copied statement with every TIGHT2_CALLS call replaced (comments untouched)."""
    if '(' not in line or line.lstrip().startswith('/*'):
        return line

    def sub(m):
        counts[m.group(1)] = counts.get(m.group(1), 0) + 1
        return TIGHT2_CALLS[m.group(1)] + '('
    return TIGHT2_CALL.sub(sub, line)


def tight4_rewrite(body, counts):
    """The tight2 statements of one instruction with its store made inline when it has
    exactly one store call (comments untouched); otherwise unchanged."""
    found = [(i, m) for i, line in enumerate(body) if not line.lstrip().startswith('/*')
             for m in TIGHT4_CALL.finditer(COMMENT.sub('', line))]
    if len(found) != 1:
        counts['kept'] = counts.get('kept', 0) + len(found)
        return body
    i, m = found[0]
    if len(TIGHT4_CALL.findall(body[i])) != 1:   # the call is not inside a comment of that line
        counts['kept'] = counts.get('kept', 0) + 1
        return body
    counts[m.group(1)] = counts.get(m.group(1), 0) + 1
    out = list(body)
    out[i] = TIGHT4_CALL.sub(lambda x: TIGHT4_CALLS[x.group(1)] + '(', body[i])
    return out


def flags_rewrite(line, counts):
    """--flags: every flag updater call of a copied statement made inline (comments untouched)."""
    if FLAG_PREFIX not in line or line.lstrip().startswith('/*'):
        return line

    def sub(m):
        counts[m.group(1)] = counts.get(m.group(1), 0) + 1
        return FLAG_CALLS[m.group(1)] + '('
    return FLAG_CALL.sub(sub, line)


def cold_rewrite(line, counts):
    """--cold: the tight slow branches of one output line as out-of-line calls (else unchanged)."""
    m = COLD_PRE.match(line)
    if m:
        counts['cold_prologues'] += 1
        return COLD_PRE_NEW % (m.group(1), m.group(3), m.group(4), m.group(2))
    if line.lstrip().startswith('{ const uint32_t _tick = ') and line.endswith(COLD_CONTINUE_OLD) \
            and line.count('ivalice_tight_continue(') == 1:
        counts['cold_boundaries'] += 1
        return line[:-len(COLD_CONTINUE_OLD)] + COLD_CONTINUE_NEW
    return line


def tight_prologue(body, pc, thumb):
    """(new lines, number of original lines they replace) for the prologue at the start
    of body, or None when it has another shape. Expected (the translator's
    per-instruction prologue, after the R15 store):
        if (runtime_should_yield()) return;
        ++g_insn_count[g_nds_active];
        if (g_insn_hook_armed) runtime_insn_slow();
    optionally followed by ``uint32_t _cyc_X = Nu;`` lines and
    ``uint32_t _code_X = nds_code_numc(PC, K);``, which moves before the _cyc lines
    (both only initialize locals)."""
    i = 0
    while i < len(body) and body[i].strip() != YIELD_LINE:
        if body[i].strip() == CHECK or body[i].strip() == HOOK_LINE:
            return None
        i += 1
    if i + 2 >= len(body) or body[i + 1].strip() != COUNT_LINE or body[i + 2].strip() != HOOK_LINE:
        return None
    indent = body[i][:len(body[i]) - len(body[i].lstrip(' '))]
    original = '%s %s %s' % (YIELD_LINE, COUNT_LINE, HOOK_LINE)
    j = i + 3
    while j < len(body) and CYC_DECL.match(body[j]):
        j += 1
    m = CODE_DECL.match(body[j]) if j < len(body) else None
    if m and m.group(2) == '0x%08Xu' % pc:
        name, k = m.group(1), m.group(3)
        new = [indent + 'uint32_t %s;' % name,
               indent + 'if (ivalice_tight_pre(0x%08Xu, %du)) %s = ivalice_tight_code(0x%08Xu, %s);' % (pc, thumb, name, pc, k),
               indent + 'else { %s %s = nds_code_numc(0x%08Xu, %s); }' % (original, name, pc, k)]
        return body[:i] + new + body[i + 3:j], j + 1
    return body[:i] + [indent + 'if (!ivalice_tight_pre(0x%08Xu, %du)) { %s }' % (pc, thumb, original)], i + 3


def fail(message):
    raise SystemExit('prepare_region_blocks: ' + message)


def fnv(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def read_counts(paths, cpu=0):
    """(pc, thumb, vaddr, vsize, deps, fnv) -> executed count, rows of one CPU."""
    counts = {}
    for path in paths:
        for line in Path(path).read_text().splitlines():
            f = line.split()
            if len(f) != 9 or f[0] != str(cpu):
                continue
            key = (int(f[1], 16), int(f[2]), int(f[5], 16), int(f[6]), int(f[7]), int(f[8], 16))
            counts[key] = counts.get(key, 0) + int(f[3])
    return counts


def read_dispatch(path, counted=None):
    """Return (key, name) pairs, optionally limited to observed (pc, mode)."""
    lines = path.read_text().splitlines()
    spans, validations, rows = {}, {}, []
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith('static const uint8_t ') and (m := BYTES_START.match(line)):
            j = lines.index('};', i)
            spans[m.group(1)] = (i + 1, j)
            i = j + 1
            continue
        if line.startswith('static const NdsStaticValidation ') and (m := VALIDATION.match(line)):
            validations[m.group(1)] = (m[2], m[3], m[4], m[6])
        elif '{0x' in line and (m := ROW.match(line)):
            pc, mode = int(m[1], 16), int(m[2])
            if counted is None or (pc, mode) in counted:
                rows.append((pc, mode, m[3], m[4]))
        i += 1
    # Decode only byte arrays referenced by candidate rows. Several rows
    # can share one validation. The caller still checks the full key.
    out, hashes = [], {}
    for pc, thumb, fn, vname in rows:
        vaddr, vsize, bname, deps = validations[vname]
        if bname not in hashes:
            lo, hi = spans[bname]
            octets = re.findall(r'0x([0-9A-F]{2})u', ' '.join(lines[lo:hi]))
            hashes[bname] = fnv(bytes.fromhex(''.join(octets)))
        out.append(((pc, thumb, int(vaddr, 16), int(vsize), int(deps), hashes[bname]), fn))
    return out


def form_regions(executed, gap, max_rows, merge_banks=False, compatible=None):
    """executed: list of (pc, thumb, bank, fn, count). Returns regions as lists.

    Rows are grouped by (bank, mode); with merge_banks by mode only, so a function whose
    rows were translated into different banks (an extension bank that holds the
    instructions the first bank lacked) can become one region instead of a region with a
    hole (every pass through the hole leaves the region and costs a scheduler turn).
    compatible(item, bank) (merge_banks only): False when bank's memory snapshot shows other
    bytes at item's address than item was translated from. A region then also starts where a
    row and a bank of the current region disagree that way: such a region could only ever
    validate in part, and the runtime runs a region only when every row validates."""
    groups = {}
    for item in executed:
        groups.setdefault(item[1] if merge_banks else (item[2], item[1]), []).append(item)
    regions = []
    for items in groups.values():
        items.sort()
        current, banks = [], set()
        for item in items:
            split = bool(current) and (item[0] - current[-1][0] > gap or len(current) >= max_rows)
            if current and not split and compatible is not None:
                split = (not all(compatible(item, b) for b in banks) or
                         (item[2] not in banks and not all(compatible(x, item[2]) for x in current)))
            if split:
                regions.append(current)
                current, banks = [], set()
            current.append(item)
            banks.add(item[2])
        if current:
            regions.append(current)
    return regions


def row_targets(lines):
    """Constant branch targets of one live segment: the R15 constants written just before a
    tick + unwinding check (the same pattern stitch() turns into a direct goto)."""
    out = set()
    for i, line in enumerate(lines):
        if line.strip() == CHECK and i >= 2 and lines[i - 1].strip().startswith('runtime_tick('):
            m = R15_CONST.match(lines[i - 2])
            if m:
                out.add(int(m.group(1), 16))
    return out


def join_branches(regions, far, max_rows, targets, compatible):
    """--join-branches FAR: after the regions are chosen (and holes filled), runs of chosen
    regions that are neighbours in address order, of one mode, are joined into one
    region when a constant branch of one targets a row of another, the run spans at most FAR
    bytes and holds at most max_rows rows, and no contributing bank's memory snapshot disagrees
    with any row of the run (bank_snapshots; the run may mix the authored and extension banks,
    as a dispatch loop and its handlers often do). Only rows already chosen are joined (rows
    between them stay out), so the set of region rows does not change; only fewer region boundaries remain,
    e.g. between a dispatch loop and its handlers. targets: (fn, pc) -> constant targets."""
    order = sorted(regions, key=lambda r: (r[0][0], r[0][1]))
    index = {(x[0], x[1]): i for i, r in enumerate(order) for x in r}
    spans = []
    for i, r in enumerate(order):
        for x in r:
            for t in targets[(x[3], x[0])]:
                j = index.get((t, x[1]))
                if j is None or j == i:
                    continue
                lo, hi = min(i, j), max(i, j)
                run = order[lo:hi + 1]
                rows = [x2 for q in run for x2 in q]
                banks = {x2[2] for x2 in rows}
                if (rows[-1][0] - rows[0][0] <= far and len({x2[1] for x2 in rows}) == 1 and
                        all(compatible(x2, b) for x2 in rows for b in banks)):
                    spans.append((lo, hi))
    spans.sort()
    merged = []
    for lo, hi in spans:
        if merged and lo <= merged[-1][1]:
            merged[-1][1] = max(merged[-1][1], hi)
        else:
            merged.append([lo, hi])
    out, i = [], 0
    for lo, hi in merged:
        out += order[i:lo]
        run = [x for r in order[lo:hi + 1] for x in r]
        if len(run) <= max_rows and run[-1][0] - run[0][0] <= far:
            out.append(run)
        else:
            out += order[lo:hi + 1]
        i = hi + 1
    out += order[i:]
    return out


def choose(regions, coverage, total):
    """Heaviest regions first, with pairwise disjoint address spans."""
    taken, spans, covered = [], [], 0
    for region in sorted(regions, key=lambda r: -sum(x[4] for x in r)):
        if covered >= coverage * total:
            break
        lo, hi = region[0][0], region[-1][0]
        if any(not (hi < a or lo > b) for a, b in spans):
            continue
        taken.append(region)
        spans.append((lo, hi))
        covered += sum(x[4] for x in region)
    taken.sort(key=lambda r: r[0][0])
    return taken, covered


def stitch(index, region, segments, prefix='regions_cpu0', lean=False, tight=False, tight2=False, tight4=False, cold=False, flags=False):
    """C text of one region function. segments: (fn, pc) -> live segment lines (label first)."""
    name = '%s_%d' % (prefix, index)
    thumb = region[0][1]
    labels = {pc for pc, *_ in region}
    dispatch = 'D_%d' % index
    out = ['/* region %d: %s %s 0x%08X..0x%08X, %d instructions, %d executed */' % (
        index, '+'.join(sorted({x[2] for x in region})), 'thumb' if thumb else 'arm', region[0][0], region[-1][0], len(region),
        sum(x[4] for x in region)),
        'void %s(void) {' % name, '%s:' % dispatch,
        '    switch (g_cpu.R[15] | ((g_cpu.cpsr >> 5) & 1u)) {']
    out += ['        case 0x%08Xu: goto L_%08X;' % (pc | thumb, pc) for pc, *_ in region]
    out += ['        default: ivalice_block_leave(); return;', '    }']
    stats = dict(direct=0, dispatched=0, lean_boundaries=0, full_boundaries=0, tight_prologues=0, lean_prologues=0,
                 tight_boundaries=0, tight2_calls={}, tight4_stores={}, cold_prologues=0, cold_boundaries=0, flag_calls={})
    for pc, _, _, fn, _ in region:
        lines = segments[(fn, pc)]
        assert LABEL.match(lines[0]) and int(LABEL.match(lines[0]).group(1), 16) == pc
        body = lines[1:]
        mode_change = any(MODE_CHANGE.search(l) for l in body)
        inline = lean and lean_safe(body)
        if tight2:  # after the checks above, which read the original calls
            body = [tight2_rewrite(l, stats['tight2_calls']) for l in body]
        if tight4:
            body = tight4_rewrite(body, stats['tight4_stores'])
        if flags:
            body = [flags_rewrite(l, stats['flag_calls']) for l in body]
        out.append('L_%08X: {' % pc)
        first = 0
        pro = tight_prologue(body, pc, thumb) if tight else None
        if tight:
            stats['tight_prologues' if pro else 'lean_prologues'] += 1
        if pro:
            out += pro[0]
            first = pro[1]
        for i, line in enumerate(body):
            if i < first:
                continue
            if line.strip() != CHECK:
                if lean and line.strip() == HOOK_LINE:
                    line = line.replace(HOOK_LINE, LEAN_HOOK_LINE)
                out.append(line)
                continue
            indent = line[:len(line) - len(line.lstrip(' '))]
            target = None
            if i >= 2 and body[i - 1].strip().startswith('runtime_tick(') and R15_CONST.match(body[i - 2]):
                target = int(R15_CONST.match(body[i - 2]).group(1), 16)
            tick = TICK.match(out[-1]) if tight and inline and i > first and out[-1] == body[i - 1] else None
            if tick and tick.group(1) == indent:
                out[-1] = indent + TIGHT_CONTINUE % tick.group(2)
                stats['tight_boundaries'] += 1
            else:
                out.append(indent + (LEAN_CONTINUE if inline else CONTINUE))
            if lean:
                stats['lean_boundaries' if inline else 'full_boundaries'] += 1
            if target is not None and target in labels and not mode_change:
                out.append(indent + 'goto L_%08X;' % target)
                stats['direct'] += 1
            else:
                out.append(indent + 'goto %s;' % dispatch)
                stats['dispatched'] += 1
        out += ['    runtime_unimplemented_op("region instruction fell through", 0x%08Xu); return;' % pc, '    }']
    out += ['}', '']
    if cold:
        out = [cold_rewrite(l, stats) for l in out]
    return name, out, stats


def acceptable(lines, pc):
    """A live segment that can be copied into a region scope."""
    if not lines or not LABEL.match(lines[0]):
        return False
    for line in lines[1:]:
        # Another label or a goto would refer to code that is not copied.
        if LABEL.match(line) or line.lstrip().startswith(('static ', '#')) or 'goto ' in line:
            return False
    return any(l.strip() == CHECK for l in lines)


def wanted_bodies(path, names):
    """Skip unused functions without iterating over every line of large banks."""
    found = {}
    if not names:
        return found
    # The generator puts each definition and its closing brace at column
    # zero. Keep partial lines across reads, and normalize CRLF as before.
    pending = ''
    fragments = []
    name = None
    with open(path, 'r') as source:
        while True:
            chunk = source.read(1024 * 1024)
            data = pending + chunk
            if not chunk:
                if not pending:
                    break
                data += '\n'
            start = 0
            while True:
                if name is not None:
                    end = data.find('\n}\n', start)
                    if end < 0:
                        # Only the last two characters can start a closing
                        # delimiter split across reads. Scan each chunk once.
                        keep = max(start, len(data) - 2)
                        fragments.append(data[start:keep])
                        start = keep
                        break
                    body = data[start:end]
                    if fragments:
                        fragments.append(body)
                        body = ''.join(fragments)
                        fragments.clear()
                    found[name] = body.split('\n')[1:]
                    if len(found) == len(names):
                        return found
                    name = None
                    start = end + 3
                if not data.startswith('void ', start):
                    pos = data.find('\nvoid ', start)
                    if pos < 0:
                        start = data.rfind('\n') + 1
                        break
                    start = pos + 1
                end = data.find('\n', start)
                if end < 0:
                    break
                match = FUNC_START.match(data[start:end])
                if match and match.group(1) in names:
                    name = match.group(1)
                    start = end
                else:
                    start = end + 1
            if not chunk:
                break
            pending = data[start:]
    return found


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--package', type=Path, required=True)
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--counts', type=Path, action='append', required=True)
    ap.add_argument('--coverage', type=float, default=0.98)
    ap.add_argument('--gap', type=int, default=64)
    ap.add_argument('--max-rows', type=int, default=256)
    ap.add_argument('--cpus', default='0,1', help='CPUs to build regions for (0 = ARM9, 1 = ARM7)')
    ap.add_argument('--lean', action='store_true', help='inline instruction boundaries (runtime IVALICE_DEV_BLOCKS=lean)')
    ap.add_argument('--tight', action='store_true', help='--lean with one-test prologues and fused tick+continue')
    ap.add_argument('--tight2', action='store_true', help='--tight with the inline RAM path and folded constant timing')
    ap.add_argument('--tight4', action='store_true', help='--tight2 with the inline RAM store for single-store instructions')
    ap.add_argument('--cold', action='store_true', help='with --tight*: the slow prologue/boundary branches as out-of-line calls')
    ap.add_argument('--flags', action='store_true', help='with --tight*: the flag updaters inline (the header functions the runtime uses)')
    ap.add_argument('--join-branches', type=int, default=0, metavar='FAR',
                    help='join neighbouring regions of one bank linked by a constant branch within FAR bytes')
    ap.add_argument('--join-rows', type=int, default=512, help='--join-branches: at most this many rows per joined region')
    ap.add_argument('--fill-holes', action='store_true',
                    help='add rows of other banks that lie inside a chosen region span (regions otherwise unchanged)')
    ap.add_argument('--merge-banks', action='store_true',
                    help='group rows by mode only, not by (bank, mode): regions may hold rows of several banks')
    a = ap.parse_args(argv)
    a.tight2 = a.tight2 or a.tight4
    a.tight = a.tight or a.tight2
    if a.fill_holes and a.merge_banks:
        fail('--fill-holes and --merge-banks are alternatives')
    if a.join_branches and a.merge_banks:
        fail('--join-branches works on the default (bank, mode) grouping; not with --merge-banks')
    a.lean = a.lean or a.tight
    if (a.cold or a.flags) and not a.tight:
        fail('--cold and --flags need --tight, --tight2 or --tight4')
    src, out = a.package.resolve(), a.out.resolve()
    if not (src / 'preparation.json').is_file() or not (src / 'profile.cmake').is_file():
        fail('source package lacks preparation.json/profile.cmake')
    if out.exists():
        fail('output package already exists: ' + str(out))
    if out.parent != src.parent:
        fail('derived package must sit next to the source package')

    profile = (src / 'profile.cmake').read_text()
    cpus = [int(c) for c in a.cpus.split(',')]
    built, notes = {}, {}
    for cpu in cpus:
        result = build_cpu(src, cpu, profile, a)
        if isinstance(result, str):
            notes[cpu] = result
        else:
            built[cpu] = result
    if not built:
        fail('no regions chosen: ' + '; '.join('cpu%d: %s' % kv for kv in notes.items()))

    out.mkdir()
    for f in src.iterdir():
        if f.is_file():
            shutil.copy2(f, out / f.name)
    profile = (out / 'profile.cmake').read_text()
    for old in ('blocks_cpu0.c', 'blocks_cpu0_rows.c'):
        profile = profile.replace(' "${CMAKE_CURRENT_LIST_DIR}/%s"' % old, '')
    main_c = (out / 'private_main.c').read_text()
    main_c = re.sub(r'p\.blocks\[[01]\]=\(DevBlockBank\)\{[^}]*\};', '', main_c)
    hook, bind = '#include "extra_banks.inc"\n', 'private_bind_banks(&p);'
    if main_c.count(hook) != 1 or main_c.count(bind) != 1:
        fail('private_main.c layout not recognized')
    all_files, per_cpu = [], {}
    for cpu, r in sorted(built.items()):
        prefix = 'regions_cpu%d' % cpu
        files = []
        for i, text in enumerate(r['shards']):
            fname = '%s_%02d.c' % (prefix, i)
            (out / fname).write_text('\n'.join(text) + '\n')
            files.append(fname)
        (out / (prefix + '_rows.c')).write_text('\n'.join(r['rows_text']) + '\n')
        files.append(prefix + '_rows.c')
        m = re.search(r'set\(dev_cpu%d_extra_sources ([^\n]*)\)' % cpu, profile)
        if not m:
            fail('profile.cmake lacks dev_cpu%d_extra_sources' % cpu)
        added = ''.join(' "${CMAKE_CURRENT_LIST_DIR}/%s"' % f for f in files)
        profile = profile[:m.end(1)] + added + profile[m.end(1):]
        main_c = main_c.replace(hook, hook + 'extern const NdsDispatchEntry g_dispatch_%s[];extern const unsigned g_dispatch_%s_len;'
                                'extern void (*const g_block_verified_%s[])(void);\n' % (prefix, prefix, prefix))
        main_c = main_c.replace(bind, bind + 'p.blocks[%d]=(DevBlockBank){g_dispatch_%s,g_block_verified_%s,g_dispatch_%s_len};'
                                % (cpu, prefix, prefix, prefix))
        all_files += files
        per_cpu[str(cpu)] = r['receipt']
    (out / 'profile.cmake').write_text(profile)
    (out / 'private_main.c').write_text(main_c)
    receipt = dict(tool='tools/prepare_region_blocks.py', source_package=str(src),
                   counts=[str(p) for p in a.counts], coverage_target=a.coverage, gap=a.gap, max_rows=a.max_rows,
                   codegen=('tight4' if a.tight4 else 'tight2' if a.tight2 else 'tight' if a.tight else 'lean' if a.lean else 'plain')
                   + ('+cold' if a.cold else '') + ('+flags' if a.flags else '') + ('+merge' if a.merge_banks else '') + ('+fill' if a.fill_holes else '') + ('+join%d' % a.join_branches if a.join_branches else ''),
                   cpus=per_cpu, skipped_cpus={str(k): v for k, v in notes.items()},
                   files={n: hashlib.sha256((out / n).read_bytes()).hexdigest() for n in all_files + ['profile.cmake', 'private_main.c']})
    # Top-level summary of the first CPU built (ARM9 when present), for older readers.
    receipt.update(per_cpu[str(min(built))])
    prep = json.loads((out / 'preparation.json').read_text())
    prep.pop('block_bank', None)
    prep['region_bank'] = receipt
    (out / 'preparation.json').write_text(json.dumps(prep, indent=2))
    (out / 'region-bank.json').write_text(json.dumps(receipt, indent=2))
    print(json.dumps({k: receipt[k] for k in receipt if k != 'files'}, indent=1))


def fill_holes(regions, kept, compatible, pcs_of, row_segments):
    """--fill-holes: the chosen (default) regions, plus every not-chosen row that lies strictly
    inside the address span of a chosen region of the same mode, when the row's bank function
    holds only this instruction, its segment is its own, and no contributing bank's snapshot
    disagrees (compatible, both ways). Spans do not change, so the regions stay disjoint; only
    holes left by rows of other banks are closed. Returns (regions, added executed count)."""
    import bisect
    taken = {(x[0], x[1]) for r in regions for x in r}
    spans = sorted((r[0][1], r[0][0], r[-1][0], i) for i, r in enumerate(regions))
    keys = [(t, lo) for t, lo, _, _ in spans]
    out = [list(r) for r in regions]
    added = 0
    for x in sorted(kept):
        if (x[0], x[1]) in taken or len(pcs_of[x[3]]) != 1:
            continue
        label = LABEL.match(row_segments[(x[3], x[0])][0])
        if not label or int(label.group(1), 16) != x[0]:
            continue
        k = bisect.bisect_right(keys, (x[1], x[0])) - 1
        if k < 0 or spans[k][0] != x[1] or not spans[k][1] < x[0] < spans[k][2]:
            continue
        region = out[spans[k][3]]
        banks = {y[2] for y in region}
        if not all(compatible(x, b) for b in banks) or not all(compatible(y, x[2]) for y in region):
            continue
        region.append(x)
        region.sort()
        added += x[4]
    return out, added


def bank_snapshots(src, executed, key_of):
    """--merge-banks: compatible(item, bank) from each bank's memory snapshot (BANK.bin loaded at
    the BANK.toml load_address). True when the bank has no snapshot or it does not cover the
    item's validated bytes (nothing known), else whether the snapshot's bytes there hash like the
    bytes the item was translated from."""
    snaps = {}
    for bank in {x[2] for x in executed}:
        image, toml = src / (bank + '.bin'), src / (bank + '.toml')
        m = re.search(r'^load_address=(\d+)$', toml.read_text(), re.M) if toml.is_file() and image.is_file() else None
        if m:
            snaps[bank] = (int(m.group(1)), image.read_bytes())

    def compatible(item, bank):
        if bank == item[2] or bank not in snaps:
            return True
        _, _, vaddr, vsize, _, digest = key_of[item]
        load, image = snaps[bank]
        if vaddr < load or vaddr + vsize > load + len(image):
            return True
        return fnv(image[vaddr - load:vaddr - load + vsize]) == digest
    return compatible


def bank_stems(src, cpu, profile):
    """Banks of one CPU: authored_cpuN plus every bank listed in dev_cpuN_extra_sources."""
    stems = ['authored_cpu%d' % cpu]
    m = re.search(r'set\(dev_cpu%d_extra_sources ([^\n]*)\)' % cpu, profile)
    for name in (re.findall(r'/([\w.]+)"', m.group(1)) if m else []):
        stem = re.sub(r'(_dispatch|_identity)?\.c$', '', name)
        if stem not in stems:
            stems.append(stem)
    return [s for s in stems if (src / (s + '_dispatch.c')).is_file() and (src / (s + '.c')).is_file()]


def build_cpu(src, cpu, profile, a):
    """Regions of one CPU, or a string saying why there are none."""
    counts = read_counts(a.counts, cpu)
    total = sum(counts.values())
    if not total:
        return 'no row counts'
    candidates = {}
    counted = {(key[0], key[1]) for key in counts}
    for stem in bank_stems(src, cpu, profile):
        for key, fn in read_dispatch(src / (stem + '_dispatch.c'), counted):
            if key in counts:
                candidates.setdefault(key, []).append((fn, stem))
    executed, unmatched, ambiguous, key_of = [], 0, 0, {}
    for key, count in counts.items():
        fns = candidates.get(key, [])
        if not fns:
            unmatched += count
        elif len(set(fns)) > 1:
            ambiguous += count
        else:
            executed.append((key[0], key[1], fns[0][1], fns[0][0], count))
            key_of[(key[0], key[1], fns[0][1], fns[0][0], count)] = key
    # One row per (pc, mode) in the block table: keep the most executed version.
    best = {}
    for item in executed:
        k = (item[0], item[1])
        if k not in best or item[4] > best[k][4]:
            best[k] = item
    executed = list(best.values())

    # Live segments of every executed instruction, read once per bank file.
    by_bank = {}
    for item in executed:
        by_bank.setdefault(item[2], set()).add(item[3])
    segments = {}
    pc_of = {x[3]: x[0] for x in executed}   # from the dispatch rows, not the function name
    # A bank function can hold several instructions (rows at several pcs). By default the
    # segment of one of its pcs is kept for the function (a region holding another of its
    # rows stops the tool; none of the packages so far had one). --merge-banks and --fill-holes
    # (which may be used with a larger --gap) can put such rows into regions, so they leave rows
    # of multi-row functions out (regions keep copying only single-instruction functions).
    pcs_of = {}
    for x in executed:
        pcs_of.setdefault(x[3], set()).add(x[0])
    for bank, names in sorted(by_bank.items()):
        bodies = wanted_bodies(src / (bank + '.c'), names)
        for fn, body in bodies.items():
            if (a.merge_banks or a.fill_holes or a.join_branches) and len(pcs_of[fn]) > 1:
                continue
            pc = pc_of[fn]
            seg = live_segments(body).get(pc)
            lines = None if seg is None else ['L_%08X:' % pc] + seg
            if lines is not None and acceptable(lines, pc):
                segments[(fn, pc) if a.merge_banks else fn] = lines
    seg_key = (lambda x: (x[3], x[0])) if a.merge_banks else (lambda x: x[3])
    kept = [x for x in executed if seg_key(x) in segments]
    rejected = sum(x[4] for x in executed if seg_key(x) not in segments)
    row_segments = {(x[3], x[0]): segments[seg_key(x)] for x in kept}

    compatible = bank_snapshots(src, executed, key_of) if a.merge_banks or a.fill_holes or a.join_branches else None
    regions, covered = choose(form_regions(kept, a.gap, a.max_rows, a.merge_banks, compatible if a.merge_banks else None),
                              a.coverage, total)
    filled = 0
    if a.fill_holes:
        regions, added = fill_holes(regions, kept, compatible, pcs_of, row_segments)
        covered += added
        filled = added
    joined = 0
    if a.join_branches:
        before = len(regions)
        regions = join_branches(regions, a.join_branches, a.join_rows,
                                {(x[3], x[0]): row_targets(row_segments[(x[3], x[0])]) for r in regions for x in r}, compatible)
        joined = before - len(regions)
        if a.fill_holes:   # a joined region's span covers the rows between its parts: fill those too
            regions, added = fill_holes(regions, kept, compatible, pcs_of, row_segments)
            covered += added
            filled += added
    if not regions:
        return 'no regions chosen'
    prefix = 'regions_cpu%d' % cpu
    shards, shard, shard_rows, names = [], [], 0, []
    stats = dict(direct=0, dispatched=0, lean_boundaries=0, full_boundaries=0, tight_prologues=0, lean_prologues=0,
                 tight_boundaries=0, tight2_calls={}, tight4_stores={}, cold_prologues=0, cold_boundaries=0, flag_calls={})
    header = ['/* Derived by tools/prepare_region_blocks.py; see that tool. */', '#include "runtime_arm.h"',
              'int ivalice_block_continue(void);', 'void ivalice_block_leave(void);', '']
    if a.lean:
        header += ['/* Lean boundaries: verbatim copy of runtime/dev_region_lean.h. */', '#define IVALICE_REGION_LEAN_CODE 1']
        if a.tight:
            header += ['#define IVALICE_REGION_TIGHT_CODE 1']
        if a.tight2:
            header += ['#define IVALICE_REGION_TIGHT2_CODE 1']
        if a.tight4:
            header += ['#define IVALICE_REGION_TIGHT4_CODE 1']
        if a.cold:
            header += ['#define IVALICE_REGION_COLD_CODE 1']
        header += LEAN_HEADER.read_text().replace('\r\n', '\n').rstrip('\n').split('\n') + ['']
    for index, region in enumerate(regions):
        name, text, s = stitch(index, region, row_segments, prefix, lean=a.lean, tight=a.tight, tight2=a.tight2, tight4=a.tight4,
                               cold=a.cold, flags=a.flags)
        names.append(name)
        for k in stats:
            if k in ('tight2_calls', 'tight4_stores', 'flag_calls'):
                for call, n in s[k].items():
                    stats[k][call] = stats[k].get(call, 0) + n
            else:
                stats[k] += s[k]
        shard += text
        shard_rows += len(region)
        if shard_rows >= SHARD_ROWS or index == len(regions) - 1:
            shards.append(header + shard)
            shard, shard_rows = [], 0
    rows = []
    for index, region in enumerate(regions):
        for pc, thumb, _, fn, _ in region:
            rows.append((pc, thumb, names[index], fn))
    rows.sort(key=lambda r: (r[0], r[1]))
    r_out = ['/* Derived by tools/prepare_region_blocks.py. */', '#include "runtime_arm.h"']
    r_out += ['void %s(void);' % n for n in names]
    r_out += ['void %s(void);' % fn for fn in sorted({r[3] for r in rows})]
    r_out += ['const NdsDispatchEntry g_dispatch_%s[] = {' % prefix]
    r_out += ['    {0x%08Xu, %du, %s, 0},' % (pc, thumb, name) for pc, thumb, name, _ in rows]
    r_out += ['};', 'const unsigned g_dispatch_%s_len = %du;' % (prefix, len(rows)),
              '/* Per row: the per-instruction function whose code the region copied. */',
              'void (*const g_block_verified_%s[])(void) = {' % prefix]
    r_out += ['    %s,' % r[3] for r in rows] + ['};', '']
    receipt = dict(counted_instructions=total, covered_instructions=covered, covered_fraction=covered / total,
                   unmatched_instructions=unmatched, ambiguous_instructions=ambiguous, rejected_instructions=rejected,
                   regions=len(regions), rows=len(rows), jumps={k: stats[k] for k in ('direct', 'dispatched')})
    if a.fill_holes:
        receipt['filled_instructions'] = filled
    if a.join_branches:
        receipt['joined_regions'] = joined
    if a.lean:
        receipt['lean'] = {k: stats[k] for k in ('lean_boundaries', 'full_boundaries')}
    if a.tight:
        receipt['tight'] = {k: stats[k] for k in ('tight_prologues', 'lean_prologues', 'tight_boundaries')}
    if a.tight2:
        receipt['tight2_calls'] = dict(sorted(stats['tight2_calls'].items()))
    if a.tight4:
        receipt['tight4_stores'] = dict(sorted(stats['tight4_stores'].items()))
    if a.cold:
        receipt['cold'] = {k: stats[k] for k in ('cold_prologues', 'cold_boundaries')}
    if a.flags:
        receipt['flag_calls'] = dict(sorted(stats['flag_calls'].items()))
    return dict(shards=shards, rows_text=r_out, receipt=receipt)

if __name__ == '__main__':
    main()
