"""Write the C code of one region: many of the game's instructions in one function (docs/DESIGN_REGION_BLOCKS_01.md).

Called by tools/prepare_region_blocks.py, which chooses the instructions. What goes in is the C the translator wrote
for each instruction. What comes out is a function that runs them one after another without going back to the
runtime's main loop in between.

For every instruction, exactly the statements its per-instruction function can execute are copied, inside their own
``{ }`` scope. Where that function would return to the main loop (``if (runtime_unwinding()) return;``), the region
asks ``ivalice_block_continue()`` and jumps on: straight to the target's label when the instruction set R15 to a
constant just before the check, cannot have changed mode and the target is in the region; otherwise to the region's
own ``switch`` on (R15 | Thumb bit), whose default calls ``ivalice_block_leave()`` and returns. A path that falls off
the end of a copied instruction stops the program.

The options below replace parts of the copied statements by faster ones that do exactly the same. Their helpers are
in runtime/dev_region_lean.h. It is pasted into every generated file, so those need no include path.

lean    (runtime IVALICE_DEV_BLOCKS=lean) The two runtime calls of every instruction boundary are made inline: the
        hook test becomes ``ivalice_lean_pre()`` and the continue check ``ivalice_lean_continue()``. Both do what the
        call they replace does whenever the runtime has published that its rare work cannot happen, and make the
        original call otherwise. An instruction keeps ``ivalice_block_continue()`` when its statements call anything
        outside LEAN_CALLS or write the CPSR other than its T or Q bit (mode, I bit: the runtime's fast-path promise
        does not cover them).
tight   (implies lean; docs/DEV_LOG_STAGE2B_TIGHT_20261125.md) The start of an instruction becomes one test of a step
        bound the runtime publishes, ``ivalice_tight_pre``, with the original statements on its slow branch.
        ``runtime_tick(T);`` followed by a lean continue becomes ``ivalice_tight_continue(T)`` in the same way.
        Instructions whose statements do not have the expected shape keep the lean form.
tight2  (implies tight; docs/DEV_LOG_STAGE2B_STEP3_20261125.md) Guest loads call the inline RAM path
        (``ivalice_bus_read32`` etc.), which has exactly the effects of read_bus. Guest stores call
        ``bus_write_u32_slow`` etc. directly: the translator's inline ``bus_*`` always ends there, since the dev boot
        never gives its fast windows data (checked at setup). The constant timing helpers become the header functions
        the runtime defines them with, so the compiler can work the values out.
tight4  (implies tight2; docs/DEV_LOG_SLOW_FRAMES_20261126.md) The RAM store is made inline too where an instruction
        has exactly one (STR, STRH, STRB). Instructions with several (STM, PUSH) keep the calls: inlining every store
        made the functions so large that they got slower. Measured slower than tight2 as a whole; no recipe uses it.
cold    (with any tight; docs/DEV_LOG_REGION_CODE_20261126.md) The slow branches of tight move out of line, into
        ``ivalice_cold_pre`` (it reports "return" in bit 32 of its value) and ``ivalice_cold_continue`` (0 means
        return). Same statements, same order; only the host code gets smaller, because the slow branches are no
        longer copied into every instruction.
flags   (with any tight) The flag updaters ``arm_set_nz`` ... ``arm_set_nzcv_sbc`` become ``ivalice_dev_set_nz`` ...,
        force-inlined. The dev boot defines the first as calls of the second, so the flags are the same.
"""
import os
from pathlib import Path
import re
import sys
from typing import NamedTuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
from prepare_block_bank import CHECK, LABEL  # noqa: E402

LEAN_HEADER = Path(__file__).resolve().parents[1] / 'runtime' / 'dev_region_lean.h'

# Lines the translator writes for every instruction, and what replaces them.
CONTINUE = 'if (runtime_unwinding() && !ivalice_block_continue()) return;'
LEAN_CONTINUE = 'if (runtime_unwinding() && !ivalice_lean_continue()) return;'
HOOK_LINE = 'if (g_insn_hook_armed) runtime_insn_slow();'
LEAN_HOOK_LINE = 'if (g_insn_hook_armed) ivalice_lean_pre();'
YIELD_LINE = 'if (runtime_should_yield()) return;'
COUNT_LINE = '++g_insn_count[g_nds_active];'
CYCLES_DECLARATION = re.compile(r'^\s*uint32_t _cyc_[0-9A-F]{8} = \d+u;$')
CODE_DECLARATION = re.compile(r'^\s*uint32_t (_code_[0-9A-F]{8}) = nds_code_numc\((0x[0-9A-F]{8}u), '
                              r'(NDS_ARM9_CODE_K\(0x[0-9A-F]{8}u, [01]\))\);$')
TICK = re.compile(r'^(\s*)runtime_tick\((.*)\);$')
TIGHT_CONTINUE = ('{ const uint32_t _tick = %s; if (!ivalice_tight_continue(_tick)) { runtime_tick(_tick); '
                  'if (runtime_unwinding() && !ivalice_block_continue()) return; } }')

# Where an instruction goes next, and whether it may have changed the processor's mode.
R15_CONSTANT = re.compile(r'^\s*g_cpu\.R\[15\] = 0x([0-9A-F]{8})u;$')
MODE_CHANGE = re.compile(r'runtime_dispatch_with_exchange|runtime_msr_cpsr|runtime_exception_return|'
                         r'runtime_restore_cpsr_from_spsr|g_cpu\.cpsr\s*[|&^]?=(?!=)')

# tight2: call -> replacement with the same arguments and the same value.
TIGHT2_CALLS = {'bus_read_u32': 'ivalice_bus_read32', 'bus_read_u16': 'ivalice_bus_read16',
                'bus_read_u8': 'ivalice_bus_read8',
                'bus_write_u32': 'bus_write_u32_slow', 'bus_write_u16': 'bus_write_u16_slow',
                'bus_write_u8': 'bus_write_u8_slow', 'runtime_mem_cycles': 'ivalice_dev_mem_cycles',
                'arm9_refill_cycles': 'ivalice_dev_refill_cycles', 'arm7_refill_cycles': 'ivalice_dev_refill_cycles',
                'arm7_cycle_combine': 'ivalice_dev_arm7_combine'}
TIGHT2_CALL = re.compile(r'\b(%s)\(' % '|'.join(TIGHT2_CALLS))
# tight4: the store call of an instruction with exactly one store -> the inline store.
TIGHT4_CALLS = {'bus_write_u32_slow': 'ivalice_bus_write32', 'bus_write_u16_slow': 'ivalice_bus_write16',
                'bus_write_u8_slow': 'ivalice_bus_write8'}
TIGHT4_CALL = re.compile(r'\b(%s)\(' % '|'.join(TIGHT4_CALLS))
# cold: the slow branches of tight -> out-of-line calls.
COLD_PRE = re.compile(r'^(\s*)else \{ if \(runtime_should_yield\(\)\) return; \+\+g_insn_count\[g_nds_active\]; '
                      r'if \(g_insn_hook_armed\) runtime_insn_slow\(\); (_code_[0-9A-F]{8}) = nds_code_numc\('
                      r'(0x[0-9A-F]{8}u), (NDS_ARM9_CODE_K\(0x[0-9A-F]{8}u, [01]\))\); \}$')
COLD_PRE_NEW = ('%selse { const uint64_t _cold = ivalice_cold_pre(%s, %s); if (_cold >> 32) return; '
                '%s = (uint32_t)_cold; }')
COLD_CONTINUE_OLD = (' if (!ivalice_tight_continue(_tick)) { runtime_tick(_tick); '
                     'if (runtime_unwinding() && !ivalice_block_continue()) return; } }')
COLD_CONTINUE_NEW = ' if (!ivalice_tight_continue(_tick) && !ivalice_cold_continue(_tick)) return; }'
# flags: the dev boot's out-of-line flag updaters -> the header's inline functions they call.
FLAG_CALLS = {'arm_set_nz': 'ivalice_dev_set_nz', 'arm_set_nzc_logic': 'ivalice_dev_set_nzc_logic',
              'arm_set_nzcv_add': 'ivalice_dev_set_nzcv_add', 'arm_set_nzcv_sub': 'ivalice_dev_set_nzcv_sub',
              'arm_set_nzcv_adc': 'ivalice_dev_set_nzcv_adc', 'arm_set_nzcv_sbc': 'ivalice_dev_set_nzcv_sbc'}
FLAG_PREFIX = os.path.commonprefix(list(FLAG_CALLS))
FLAG_CALL = re.compile(r'\b(%s)\(' % '|'.join(FLAG_CALLS))

# Calls whose effects the lean boundary's promise covers (dev_region_blocks.inc,
# rb_lean_arm): pure helpers, timing, flags, and the bus (whose device paths
# clear the promise or request an exit in the runtime).
LEAN_CALLS = {'runtime_should_yield', 'runtime_insn_slow', 'nds_code_numc', 'NDS_ARM9_CODE_K', 'arm9_cycle_combine',
              'arm7_cycle_combine', 'runtime_mem_cycles', 'runtime_trace_event', 'runtime_tick', 'runtime_unwinding',
              'arm9_refill_cycles', 'arm7_refill_cycles', 'runtime_mul_cycles', 'runtime_clz',
              'runtime_call_push_return', 'arm_cond_passes_i', 'cpsr_n', 'cpsr_z', 'cpsr_c', 'cpsr_v', 'arm_set_nz',
              'arm_set_nzc_logic', 'arm_set_nzcv_add', 'arm_set_nzcv_sub', 'arm_set_nzcv_adc', 'arm_set_nzcv_sbc',
              'arm_shift_lsl', 'arm_shift_lsr', 'arm_shift_asr', 'arm_shift_ror', 'bus_read_u8', 'bus_read_u16',
              'bus_read_u32', 'bus_write_u8', 'bus_write_u16', 'bus_write_u32', 'memcpy', 'if', 'switch', 'while',
              'for', 'return', 'sizeof'}
CALL = re.compile(r'\b([A-Za-z_]\w*)\s*\(')
COMMENT = re.compile(r'/\*.*?\*/')
CPSR_WRITE = re.compile(r'g_cpu\.cpsr\s*[|&^]?=(?!=)')
CPSR_T_OR_Q_WRITE = re.compile(r'g_cpu\.cpsr (?:\|= CPSR_[TQ]_BIT|&= ~CPSR_T_BIT);')


class CodeOptions(NamedTuple):
    """Which of the options described at the top of this file are on."""
    lean: bool = False
    tight: bool = False
    tight2: bool = False
    tight4: bool = False
    cold: bool = False
    flags: bool = False

    def name(self):
        """The strongest of the first four, then the others: "tight2+cold+flags"."""
        level = 'plain'
        for option in ('lean', 'tight', 'tight2', 'tight4'):
            if getattr(self, option):
                level = option
        return level + ('+cold' if self.cold else '') + ('+flags' if self.flags else '')


def new_statistics():
    """Counters that write_region() adds to. The calls are counted by name."""
    return dict(direct=0, dispatched=0, lean_boundaries=0, full_boundaries=0, tight_prologues=0, lean_prologues=0,
                tight_boundaries=0, tight2_calls={}, tight4_stores={}, cold_prologues=0, cold_boundaries=0,
                flag_calls={})


def file_heading(options):
    """The first lines of every generated file with regions."""
    lines = ['/* Derived by tools/prepare_region_blocks.py; see that tool. */', '#include "runtime_arm.h"',
             'int ivalice_block_continue(void);', 'void ivalice_block_leave(void);', '']
    if not options.lean:
        return lines
    lines += ['/* Lean boundaries: verbatim copy of runtime/dev_region_lean.h. */',
              '#define IVALICE_REGION_LEAN_CODE 1']
    for option in ('tight', 'tight2', 'tight4', 'cold'):
        if getattr(options, option):
            lines.append('#define IVALICE_REGION_%s_CODE 1' % option.upper())
    return lines + LEAN_HEADER.read_text().replace('\r\n', '\n').rstrip('\n').split('\n') + ['']


def lean_safe(body):
    """True when the inline boundary may follow these statements (see LEAN_CALLS)."""
    for line in body:
        code = COMMENT.sub('', line) if '/*' in line else line
        if '(' in code and any(name not in LEAN_CALLS for name in CALL.findall(code)):
            return False
        if 'g_cpu.cpsr' in code and len(CPSR_WRITE.findall(code)) != len(CPSR_T_OR_Q_WRITE.findall(code)):
            return False
    return True


def replace_calls(pattern, replacements, line, counts):
    """Give the calls that pattern finds in this line their new names, and count them."""
    def replace(match):
        counts[match.group(1)] = counts.get(match.group(1), 0) + 1
        return replacements[match.group(1)] + '('
    return pattern.sub(replace, line)


def is_comment(line):
    return line.lstrip().startswith('/*')


def tight2_rewrite(line, counts):
    """The copied statement with every TIGHT2_CALLS call replaced (comments untouched)."""
    if '(' not in line or is_comment(line):
        return line
    return replace_calls(TIGHT2_CALL, TIGHT2_CALLS, line, counts)


def flags_rewrite(line, counts):
    """Every flag updater call of a copied statement made inline (comments untouched)."""
    if FLAG_PREFIX not in line or is_comment(line):
        return line
    return replace_calls(FLAG_CALL, FLAG_CALLS, line, counts)


def tight4_rewrite(body, counts):
    """The tight2 statements of one instruction with its store made inline when it has
    exactly one store call (comments untouched); otherwise unchanged."""
    stores = [number for number, line in enumerate(body) if not is_comment(line)
              for _ in TIGHT4_CALL.finditer(COMMENT.sub('', line))]
    if len(stores) != 1:
        counts['kept'] = counts.get('kept', 0) + len(stores)
        return body
    number = stores[0]
    if len(TIGHT4_CALL.findall(body[number])) != 1:  # a comment on that line names a store, too
        counts['kept'] = counts.get('kept', 0) + 1
        return body
    return body[:number] + [replace_calls(TIGHT4_CALL, TIGHT4_CALLS, body[number], counts)] + body[number + 1:]


def cold_rewrite(line, statistics):
    """The slow branches of tight in one output line as out-of-line calls (else unchanged)."""
    match = COLD_PRE.match(line)
    if match:
        statistics['cold_prologues'] += 1
        indent, code_name, address, code_key = match.groups()
        return COLD_PRE_NEW % (indent, address, code_key, code_name)
    if line.lstrip().startswith('{ const uint32_t _tick = ') and line.endswith(COLD_CONTINUE_OLD) \
            and line.count('ivalice_tight_continue(') == 1:
        statistics['cold_boundaries'] += 1
        return line[:-len(COLD_CONTINUE_OLD)] + COLD_CONTINUE_NEW
    return line


def indent_of(line):
    return line[:len(line) - len(line.lstrip(' '))]


def tight_prologue(body, address, thumb):
    """-> (new lines, number of lines of body they replace) for the start of an instruction, or None when it has
    another shape than the translator's usual one, after the R15 store:
        if (runtime_should_yield()) return;
        ++g_insn_count[g_nds_active];
        if (g_insn_hook_armed) runtime_insn_slow();
    optionally followed by ``uint32_t _cyc_X = Nu;`` lines and ``uint32_t _code_X = nds_code_numc(ADDRESS, KEY);``,
    which moves before the _cyc lines (both only initialize locals)."""
    first = 0
    while first < len(body) and body[first].strip() != YIELD_LINE:
        if body[first].strip() in (CHECK, HOOK_LINE):
            return None
        first += 1
    if [line.strip() for line in body[first:first + 3]] != [YIELD_LINE, COUNT_LINE, HOOK_LINE]:
        return None
    indent = indent_of(body[first])
    original = '%s %s %s' % (YIELD_LINE, COUNT_LINE, HOOK_LINE)

    after_cycles = first + 3
    while after_cycles < len(body) and CYCLES_DECLARATION.match(body[after_cycles]):
        after_cycles += 1
    code = CODE_DECLARATION.match(body[after_cycles]) if after_cycles < len(body) else None
    if code and code.group(2) == '0x%08Xu' % address:
        name, key = code.group(1), code.group(3)
        new = [indent + 'uint32_t %s;' % name,
               indent + 'if (ivalice_tight_pre(0x%08Xu, %du)) %s = ivalice_tight_code(0x%08Xu, %s);'
               % (address, thumb, name, address, key),
               indent + 'else { %s %s = nds_code_numc(0x%08Xu, %s); }' % (original, name, address, key)]
        return body[:first] + new + body[first + 3:after_cycles], after_cycles + 1
    new = [indent + 'if (!ivalice_tight_pre(0x%08Xu, %du)) { %s }' % (address, thumb, original)]
    return body[:first] + new, first + 3


def rewrite_statements(body, options, statistics):
    """Apply the options that replace single calls."""
    if options.tight2:
        body = [tight2_rewrite(line, statistics['tight2_calls']) for line in body]
    if options.tight4:
        body = tight4_rewrite(body, statistics['tight4_stores'])
    if options.flags:
        body = [flags_rewrite(line, statistics['flag_calls']) for line in body]
    return body


def next_address(body, check):
    """The constant this instruction put into R15 just before the check at that line, or None."""
    if check < 2 or not body[check - 1].strip().startswith('runtime_tick('):
        return None
    match = R15_CONSTANT.match(body[check - 2])
    return int(match.group(1), 16) if match else None


def write_boundary(out, indent, options, inline, tick_line, statistics):
    """Add "may the region go on?" after an instruction. tick_line: the line just written when it is the
    instruction's own runtime_tick() and may be joined with the question, else None."""
    tick = TICK.match(tick_line) if tick_line and options.tight and inline else None
    if tick and tick.group(1) == indent:
        out[-1] = indent + TIGHT_CONTINUE % tick.group(2)
        statistics['tight_boundaries'] += 1
    else:
        out.append(indent + (LEAN_CONTINUE if inline else CONTINUE))
    if options.lean:
        statistics['lean_boundaries' if inline else 'full_boundaries'] += 1


def write_instruction(row, lines, labels, dispatch, options, statistics):
    """-> the copied statements of one instruction. lines: its label and its statements."""
    label = LABEL.match(lines[0])
    assert label and int(label.group(1), 16) == row.address
    original = lines[1:]
    # These two look at the original calls, so they come before the rewriting.
    changes_mode = any(MODE_CHANGE.search(line) for line in original)
    inline = options.lean and lean_safe(original)
    body = rewrite_statements(original, options, statistics)

    out = ['L_%08X: {' % row.address]
    first = 0
    if options.tight:
        prologue = tight_prologue(body, row.address, row.thumb)
        statistics['tight_prologues' if prologue else 'lean_prologues'] += 1
        if prologue:
            out += prologue[0]
            first = prologue[1]
    for number in range(first, len(body)):
        line = body[number]
        if line.strip() != CHECK:
            if options.lean and line.strip() == HOOK_LINE:
                line = line.replace(HOOK_LINE, LEAN_HOOK_LINE)
            out.append(line)
            continue
        indent = indent_of(line)
        has_own_tick = number > first and out[-1] == body[number - 1]
        write_boundary(out, indent, options, inline, out[-1] if has_own_tick else None, statistics)
        target = next_address(body, number)
        if target is not None and target in labels and not changes_mode:
            out.append(indent + 'goto L_%08X;' % target)
            statistics['direct'] += 1
        else:
            out.append(indent + 'goto %s;' % dispatch)
            statistics['dispatched'] += 1
    return out + ['    runtime_unimplemented_op("region instruction fell through", 0x%08Xu); return;' % row.address,
                  '    }']


def write_region(index, region, segments, name, options, statistics):
    """-> the lines of one region function. region: its rows; segments: {function: label and statements}"""
    thumb = region[0].thumb
    dispatch = 'D_%d' % index
    out = ['/* region %d: %s %s 0x%08X..0x%08X, %d instructions, %d executed */' % (
               index, '+'.join(sorted({row.bank for row in region})), 'thumb' if thumb else 'arm',
               region[0].address, region[-1].address, len(region), sum(row.count for row in region)),
           'void %s(void) {' % name, '%s:' % dispatch,
           '    switch (g_cpu.R[15] | ((g_cpu.cpsr >> 5) & 1u)) {']
    out += ['        case 0x%08Xu: goto L_%08X;' % (row.address | thumb, row.address) for row in region]
    out += ['        default: ivalice_block_leave(); return;', '    }']
    labels = {row.address for row in region}
    for row in region:
        out += write_instruction(row, segments[row.function], labels, dispatch, options, statistics)
    out += ['}', '']
    if options.cold:
        out = [cold_rewrite(line, statistics) for line in out]
    return out
