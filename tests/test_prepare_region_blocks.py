"""Authored test for tools/prepare_region_blocks.py (no game data).

A small synthetic ARM9 bank in the translator's per-instruction style (a counting
loop with a conditional backward branch, a call-like indirect exit and a copy
bank instruction) is turned into a derived package. Checks:
* rows, regions, verified table, profile/private_main rewiring, receipt;
* the copied statements are exactly the per-instruction live statements;
* direct gotos for constant in-region targets, dispatch otherwise;
* when a C compiler is available: the per-instruction functions and the stitched
  region, run against the same stub runtime, retire the same instruction trace
  and end in the same state (including a refused continue and a leave).
* --lean: the boundary helpers replace the two calls only where allowed; with a C
  compiler, lean regions with the fast path on and off stop at exactly the same
  boundaries as each other and retire the same trace as per-instruction code.
* --tight: one-test prologues and fused tick+continue; with a C compiler, tight
  regions with the fast paths on and off and per-instruction code retire the same
  trace, take the same watchdog samples, and end with the same counters, clock,
  ring, code-fetch values and registers, under step and clock bounds that move.
* --tight2: loads become the header's inline RAM path, stores the slow call the
  translator's inline store always ends in, the constant timing helpers the header's
  functions; with a C compiler, against a model of the runtime's bus fast path (page
  table filled by the full path, host pages not contiguous, page-crossing and MMIO
  accesses that must take the full call), tight2 regions retire the same trace and end
  with the same memory, last_bus_* values, read/write/note counts and registers as
  per-instruction and tight code, with the inline path on, off and under DMA; four
  mutations (a wrong page bound, a missing read count, a missing DMA check, a timing
  constant that differs from the runtime's) are caught.
* --tight4: the store of an instruction with exactly one store becomes the header's
  inline RAM store; instructions with several stores keep the calls. With a C compiler,
  against a model of the runtime's store path that uses the runtime's own write
  generations (dev_native_slice.h) and code-write watch (dev_block_watch.h): single
  stores to RAM, across a page boundary, to MMIO (exit request) and to watched code
  bytes (watch hits, one of which requests an exit), per-instruction, tight2 and tight4
  code (inline path on, off, under DMA) end with the same trace, memory, last_bus_*,
  slice store count, generation table, watch hits and write counts; five mutations of
  the inline store are caught.
"""
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import prepare_region_blocks as tool  # noqa: E402

BASE = 0x02000000


def insn(bank, pc, comment, body, exits):
    """One per-instruction function. exits: list of (indent, condition or None, target expr)."""
    name = '%s_dev_%x_arm' % (bank, pc)
    lines = ['/* 0x%08X  mode=arm */' % pc, 'void %s(void) {' % name,
             '    if (g_cpu.R[15] != 0x%08Xu) {' % pc, '        switch (g_cpu.R[15]) {',
             '            default: runtime_dispatch_bad_entry(g_cpu.R[15]); return;', '        }', '    }',
             'L_%08X:' % pc, '    /* %08X  %s */' % (pc, comment), '    g_cpu.R[15] = 0x%08Xu;' % pc,
             '    if (runtime_should_yield()) return;', '    ++g_insn_count[g_nds_active];',
             '    if (g_insn_hook_armed) runtime_insn_slow();']
    lines += ['    ' + b for b in body]
    for cond, target in exits:
        pad = '    '
        if cond:
            lines.append('    if (%s) {' % cond)
            pad = '        '
        lines.append(pad + target)
        lines.append(pad + 'runtime_tick(1u);')
        lines.append(pad + 'if (runtime_unwinding()) return;')
        lines.append(pad + '{ static NdsLinkSlot _lnk_%08X = {0, 0u, 0x%08Xu, 0};' % (pc, pc))
        lines.append(pad + '  runtime_link_fallthrough(&_lnk_%08X); }' % pc)
        lines.append(pad + 'return;')
        if cond:
            lines.append('    }')
    lines += ['}', '']
    return name, lines


def const(target):
    return 'g_cpu.R[15] = 0x%08Xu;' % target


PROGRAM = [  # (bank, offset, comment, body, exits)
    ('authored_cpu0', 0x00, 'mov r0,#0', ['g_cpu.R[0] = 0u;'], [(None, const(BASE + 4))]),
    ('authored_cpu0', 0x04, 'add r0,r0,#1', ['g_cpu.R[0] += 1u;'], [(None, const(BASE + 8))]),
    ('authored_cpu0', 0x08, 'add r1,r1,r0', ['uint32_t _cyc_02000008 = 1u;',
                                              'uint32_t _code_02000008 = nds_code_numc(0x02000008u, NDS_ARM9_CODE_K(0x02000008u, 0));',
                                              'g_cpu.R[1] += g_cpu.R[0];', 'g_cpu.R[5] += _code_02000008 + _cyc_02000008;'],
     [(None, const(BASE + 12))]),
    ('authored_cpu0', 0x0C, 'blt 0x02000004', [],
     [('g_cpu.R[0] < 5u', const(BASE + 4)), (None, const(BASE + 0x10))]),
    ('authored_cpu0', 0x10, 'mov r2,r1', ['g_cpu.R[2] = g_cpu.R[1];', 'bus_write_u32(0x04000000u, g_cpu.R[2]);'],
     [(None, const(BASE + 0x14))]),
    ('authored_cpu0', 0x14, 'bx lr', [], [(None, 'runtime_dispatch_with_exchange(g_cpu.R[14]);')]),
    ('copy_cpu0_7', 0x40, 'mov r3,#7', ['g_cpu.R[3] = 7u;'], [(None, const(BASE + 0x44))]),
    ('copy_cpu0_7', 0x44, 'b 0x02000044', [], [(None, const(BASE + 0x44))]),
]


# PROGRAM with RAM traffic in the loop body (0x04 runs five times): fast-path loads and
# stores of every width, page-crossing accesses (full path), an MMIO read, and the
# constant timing helpers feeding r5.
PROGRAM2 = [x if x[1] != 0x04 else (x[0], x[1], x[2], x[3] + [
    'g_cpu.R[6] += bus_read_u32(0x02100FFAu + g_cpu.R[0]);',
    'bus_write_u32(0x02100F00u + (g_cpu.R[0] << 2), g_cpu.R[6] ^ g_cpu.R[1]);',
    'bus_write_u16(0x02100FFCu + g_cpu.R[0], (uint16_t)(g_cpu.R[0] * 0x0101u));',
    'g_cpu.R[7] += bus_read_u8(0x02101000u + g_cpu.R[0]) + bus_read_u16(0x02100F00u) + bus_read_u32(0x04000100u);',
    'bus_write_u8(0x02101010u + g_cpu.R[0], (uint8_t)(g_cpu.R[0] + 0x40u));',
    'g_cpu.R[5] += runtime_mem_cycles(0x02100000u, 4u, 0u) + arm9_refill_cycles(0x02000008u);'], x[4]) for x in PROGRAM]


# PROGRAM2 plus single-store instructions (--tight4): 0x08 a 32-bit store that walks across
# a page boundary (one store crosses it: full path), 0x0C a byte store into watched code
# bytes, 0x10 (already) a single MMIO store. 0x04 keeps its three stores (calls).
PROGRAM4 = [x if x[1] not in (0x08, 0x0C) else (x[0], x[1], x[2], x[3] + (
    ['bus_write_u32(0x02100FF6u + (g_cpu.R[0] << 1), g_cpu.R[0] * 0x01010101u);'] if x[1] == 0x08 else
    ['bus_write_u8(0x02100010u + g_cpu.R[0], (uint8_t)(g_cpu.R[0] + 0x21u));']), x[4]) for x in PROGRAM2]


# PROGRAM2 plus flag updates (--flags): every updater, with values that set and clear N, Z, C
# and V across the loop; r5 folds the flags in, so a wrong flag changes the printed state.
PROGRAM5 = [x if x[1] not in (0x04, 0x08) else (x[0], x[1], x[2], x[3] + (
    ['arm_set_nzcv_sub(g_cpu.R[0], 3u, g_cpu.R[0] - 3u);', 'g_cpu.R[5] += g_cpu.cpsr >> 28;',
     'arm_set_nzcv_add(g_cpu.R[0] << 30, 0xC0000000u, (g_cpu.R[0] << 30) + 0xC0000000u);',
     'g_cpu.R[5] = (g_cpu.R[5] << 3) ^ (g_cpu.cpsr >> 28);',
     'arm_set_nzc_logic(g_cpu.R[0] & 2u, g_cpu.R[0] & 1u);', 'g_cpu.R[5] ^= g_cpu.cpsr >> 24;'] if x[1] == 0x04 else
    ['arm_set_nzcv_adc(0x7FFFFFFFu, g_cpu.R[0] & 1u, (g_cpu.cpsr >> 29) & 1u, 0x7FFFFFFFu + (g_cpu.R[0] & 1u) + ((g_cpu.cpsr >> 29) & 1u));',
     'g_cpu.R[5] += g_cpu.cpsr >> 28;',
     'arm_set_nzcv_sbc(g_cpu.R[0], 2u, (g_cpu.cpsr >> 29) & 1u, g_cpu.R[0] - 2u - (1u - ((g_cpu.cpsr >> 29) & 1u)));',
     'g_cpu.R[5] = (g_cpu.R[5] * 7u) ^ (g_cpu.cpsr >> 28);',
     'arm_set_nz(g_cpu.R[0] - 5u);', 'g_cpu.R[5] += g_cpu.cpsr >> 28;']), x[4]) for x in PROGRAM2]
# The dev boot's flag updaters as written before --flags (ivalice_dev_boot.c, slow-frames-2):
# the per-instruction banks of the --flags tests call these.
FLAGS_DEFS = r'''
static void flags_model(uint32_t mask, uint32_t f) { g_cpu.cpsr = (g_cpu.cpsr & ~mask) | (f & mask); }
void arm_set_nz(uint32_t r) { flags_model(0xc0000000u, (r & 0x80000000u) | (r == 0 ? 0x40000000u : 0)); }
void arm_set_nzc_logic(uint32_t r, uint32_t carry) { arm_set_nz(r); flags_model(0x20000000u, (carry & 1u) << 29); }
void arm_set_nzcv_add(uint32_t a, uint32_t b, uint32_t r) { arm_set_nz(r); flags_model(0x30000000u, ((uint64_t)a + b > 0xffffffffu ? 0x20000000u : 0) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }
void arm_set_nzcv_sub(uint32_t a, uint32_t b, uint32_t r) { arm_set_nz(r); flags_model(0x30000000u, (a >= b ? 0x20000000u : 0) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }
void arm_set_nzcv_adc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) { arm_set_nz(r); flags_model(0x30000000u, ((uint64_t)a + b + c > 0xffffffffu ? 0x20000000u : 0) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }
void arm_set_nzcv_sbc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) { arm_set_nz(r); flags_model(0x30000000u, ((uint64_t)a >= (uint64_t)b + (1 - c) ? 0x20000000u : 0) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }
'''
FLAGS_DECLS = ('\nvoid arm_set_nz(uint32_t r); void arm_set_nzc_logic(uint32_t r, uint32_t c);\n'
               'void arm_set_nzcv_add(uint32_t a, uint32_t b, uint32_t r); void arm_set_nzcv_sub(uint32_t a, uint32_t b, uint32_t r);\n'
               'void arm_set_nzcv_adc(uint32_t a, uint32_t b, uint32_t c, uint32_t r);\n'
               'void arm_set_nzcv_sbc(uint32_t a, uint32_t b, uint32_t c, uint32_t r);\n')

def write_bank(pkg, program=PROGRAM):
    banks, dispatch = {}, {}
    for bank, off, comment, body, exits in program:
        name, lines = insn(bank, BASE + off, comment, body, exits)
        banks.setdefault(bank, ['#include "runtime_arm.h"']).extend(lines)
        word = (BASE + off) & 0xFFFFFFFF
        data = bytes([off, 0x10, 0xA0, 0xE3])
        dispatch.setdefault(bank, []).append((BASE + off, name, data))
    counts = []
    for bank, rows in dispatch.items():
        (pkg / (bank + '.c')).write_text('\n'.join(banks[bank]) + '\n')
        text = ['#include "runtime_arm.h"']
        for i, (pc, name, data) in enumerate(rows):
            v = 'g_validation_%s__%d' % (bank, i)
            text += ['static const uint8_t %s_bytes[] = {' % v, '    ' + ','.join('0x%02Xu' % b for b in data) + ',', '};']
            text += ['static const NdsStaticValidation %s = {0x%08Xu, 4u, %s_bytes, 0, 0u};' % (v, pc, v)]
            counts.append('0 %08x 0 %d 0 %08x 4 0 %08x' % (pc, 100 + i, pc, tool.fnv(data)))
        text += ['const NdsDispatchEntry g_dispatch_%s[] = {' % bank]
        text += ['    {0x%08Xu, 0u, %s, &g_validation_%s__%d},' % (pc, name, bank, i) for i, (pc, name, _) in enumerate(rows)]
        text += ['};']
        (pkg / (bank + '_dispatch.c')).write_text('\n'.join(text) + '\n')
    counts.append('1 03800000 0 999 0 03800000 4 0 00000000')   # ARM7 rows are ignored
    counts.append('0 02000100 0 5 0 02000100 4 0 12345678')     # unmatched row
    return counts


STUB = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint32_t R[16], cpsr; } Cpu;
typedef struct { int a; unsigned b; uint32_t target; int d; } NdsLinkSlot;
extern Cpu g_cpu; extern uint64_t g_insn_count[2]; extern unsigned g_nds_active, g_insn_hook_armed;
void runtime_insn_slow(void); int runtime_unwinding(void); int runtime_should_yield(void);
void runtime_tick(uint32_t); void runtime_dispatch_bad_entry(uint32_t); void runtime_dispatch_with_exchange(uint32_t);
void runtime_link_fallthrough(NdsLinkSlot*); void runtime_unimplemented_op(const char*, uint32_t);
typedef struct { uint32_t addr, size; const uint8_t* expected; const void* deps; uint32_t count; } NdsStaticValidation;
typedef struct { uint32_t addr; uint8_t thumb; void (*fn)(void); const NdsStaticValidation* validation; } NdsDispatchEntry;
#define NDS_ARM9_CODE_K(pc, thumb) 0x08120101u
uint32_t nds_code_numc(uint32_t pc, uint32_t k);
void bus_write_u32(uint32_t a, uint32_t v);
'''

HARNESS = r'''
#include "runtime_arm.h"
Cpu g_cpu; uint64_t g_insn_count[2]; unsigned g_nds_active, g_insn_hook_armed = 1;
static int unwinding, leave, in_block; static unsigned steps, refuse_at, limit_steps; static uint64_t cycles;
static uint32_t trace[256];
void runtime_insn_slow(void) { trace[steps++ & 255] = g_cpu.R[15]; unwinding = 1; }
int runtime_unwinding(void) { return unwinding; }
int runtime_should_yield(void) { return 0; }
void runtime_tick(uint32_t n) { cycles += n; }
void runtime_dispatch_bad_entry(uint32_t pc) { printf("bad entry %08x\n", pc); }
void runtime_dispatch_with_exchange(uint32_t pc) { g_cpu.cpsr = (g_cpu.cpsr & ~32u) | ((pc & 1u) << 5); g_cpu.R[15] = pc & ~1u; }
void runtime_link_fallthrough(NdsLinkSlot* s) { (void)s; }
void runtime_unimplemented_op(const char* op, uint32_t pc) { printf("unimplemented %s %08x\n", op, pc); }
int ivalice_block_continue(void) { if (!in_block || steps == refuse_at || steps >= limit_steps) return 0; unwinding = 0; return 1; }
void ivalice_block_leave(void) { leave = 1; }
uint32_t nds_code_numc(uint32_t pc, uint32_t k) { (void)pc; return k & 0xFFu; }
void bus_write_u32(uint32_t a, uint32_t v) { (void)a; (void)v; }
FUNCS
static void (*per_insn(uint32_t pc))(void) { switch (pc) { CASES default: return 0; } }
static void run(int blocks, unsigned limit) {
    memset(&g_cpu, 0, sizeof(g_cpu)); g_cpu.R[15] = 0x02000000u; g_cpu.R[14] = 0x02000040u;
    steps = 0; cycles = 0; refuse_at = 7; limit_steps = limit;
    while (steps < limit) {
        void (*fn)(void) = blocks ? REGION_OF : per_insn(g_cpu.R[15]);
        if (!fn) fn = per_insn(g_cpu.R[15]);
        unwinding = 0; leave = 0; in_block = blocks;
        fn();
    }
    printf("%d steps=%u cycles=%llu r0=%u r1=%u r2=%u r3=%u pc=%08x trace", blocks, steps, (unsigned long long)cycles,
           g_cpu.R[0], g_cpu.R[1], g_cpu.R[2], g_cpu.R[3], g_cpu.R[15]);
    for (unsigned i = 0; i < steps && i < 256; ++i) printf(" %x", trace[i] & 0xff);
    printf("\n");
}
int main(void) { run(0, 40); run(1, 40); return 0; }
'''


LEAN_STUB = r'''
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { uint32_t R[16], cpsr; } Cpu;
typedef struct { int a; unsigned b; uint32_t target; int d; } NdsLinkSlot;
extern Cpu g_cpu; extern uint64_t g_insn_count[2]; extern unsigned g_nds_active, g_insn_hook_armed;
extern unsigned long long g_runtime_cycles; extern unsigned char g_nds_unwinding;
void runtime_insn_slow(void); int runtime_unwinding(void); int runtime_should_yield(void);
void runtime_tick(uint32_t); void runtime_dispatch_bad_entry(uint32_t); void runtime_dispatch_with_exchange(uint32_t);
void runtime_link_fallthrough(NdsLinkSlot*); void runtime_unimplemented_op(const char*, uint32_t);
typedef struct { uint32_t addr, size; const uint8_t* expected; const void* deps; uint32_t count; } NdsStaticValidation;
typedef struct { uint32_t addr; uint8_t thumb; void (*fn)(void); const NdsStaticValidation* validation; } NdsDispatchEntry;
#define NDS_ARM9_CODE_K(pc, thumb) 0x08120101u
uint32_t nds_code_numc(uint32_t pc, uint32_t k);
void bus_write_u32(uint32_t a, uint32_t v);
'''

# Models the runtime's commit and stop rules: a clock bound per "slice" (13 cycles,
# whole run 60), an exit request raised by the 7th instruction's statements, and
# the published lean state armed after every continue the full path grants.
LEAN_HARNESS = r'''
#include "runtime_arm.h"
#include "dev_region_lean.h"
Cpu g_cpu; uint64_t g_insn_count[2]; unsigned g_nds_active, g_insn_hook_armed = 1;
unsigned long long g_runtime_cycles; unsigned char g_nds_unwinding;
IvaliceRegionLean ivalice_region_lean_v1;
#define L ivalice_region_lean_v1
static unsigned long long steps, thumb_steps, cycles[2], bound, entries, full_calls;
static IvaliceLeanTrace ring[32];
static int in_block, lean_on, stopped; static unsigned ticks; static uint32_t trace[256];
void runtime_insn_slow(void) {
    ring[steps & 31u].cpu = 0; ring[steps & 31u].pc = g_cpu.R[15]; ring[steps & 31u].thumb = 0;
    ++steps; g_nds_unwinding = 1;
}
int runtime_unwinding(void) { return g_nds_unwinding; }
int runtime_should_yield(void) { return 0; }
void runtime_tick(uint32_t n) { g_runtime_cycles += n; trace[ticks++ & 255] = g_cpu.R[15]; if (ticks == 7) L.exit = 1; }
void runtime_dispatch_bad_entry(uint32_t pc) { printf("bad entry %08x\n", pc); }
void runtime_dispatch_with_exchange(uint32_t pc) { g_cpu.cpsr = (g_cpu.cpsr & ~32u) | ((pc & 1u) << 5); g_cpu.R[15] = pc & ~1u; }
void runtime_link_fallthrough(NdsLinkSlot* s) { (void)s; }
void runtime_unimplemented_op(const char* op, uint32_t pc) { printf("unimplemented %s %08x\n", op, pc); }
static void arm(void) { L.ok = (unsigned char)lean_on; L.cycle_limit = bound; }
static void commit(void) { if (g_runtime_cycles == cycles[0]) ++g_runtime_cycles; cycles[0] = g_runtime_cycles; }
int ivalice_block_continue(void) {
    ++full_calls;
    if (!in_block) return 0;
    if (steps != L.turn_steps + 1) printf("retirement mismatch\n");
    commit(); stopped = 1;
    if (L.exit) { L.exit = 0; return 0; }
    if (cycles[0] >= bound) return 0;
    stopped = 0; L.turn_steps = steps; g_nds_unwinding = 0; arm(); return 1;
}
void ivalice_block_leave(void) { stopped = 1; }
uint32_t nds_code_numc(uint32_t pc, uint32_t k) { (void)pc; return k & 0xFFu; }
void bus_write_u32(uint32_t a, uint32_t v) { (void)a; (void)v; }
FUNCS
static void (*per_insn(uint32_t pc))(void) { switch (pc) { CASES default: return 0; } }
static void run(int blocks, int lean) {
    memset(&g_cpu, 0, sizeof(g_cpu)); g_cpu.R[15] = 0x02000000u; g_cpu.R[14] = 0x02000040u;
    memset(ring, 0, sizeof(ring)); memset(&L, 0, sizeof(L));
    L.steps = &steps; L.thumb_steps = &thumb_steps; L.cycles = cycles; L.trace = ring; L.step_limit = 1000; L.pre_ok = (unsigned char)lean;
    steps = thumb_steps = cycles[0] = g_runtime_cycles = entries = full_calls = 0; ticks = 0; lean_on = lean;
    while (cycles[0] < 60) {
        void (*fn)(void) = blocks ? REGION_OF : per_insn(g_cpu.R[15]);
        if (!fn) fn = per_insn(g_cpu.R[15]);
        bound = cycles[0] + 13 < 60 ? cycles[0] + 13 : 60;
        g_runtime_cycles = cycles[0]; g_nds_unwinding = 0; in_block = blocks; L.turn_steps = steps; L.exit = 0; stopped = 0;
        if (blocks) { ++entries; arm(); }
        fn();
        L.ok = 0; in_block = 0;
        if (steps != L.turn_steps && steps != L.turn_steps + 1) printf("turn mismatch\n");
        if (!stopped && steps == L.turn_steps + 1) commit();
    }
    unsigned ring_hash = 0;
    for (unsigned i = 0; i < 32; ++i) ring_hash = ring_hash * 31u + ring[i].pc;
    printf("%d %d entries=%llu steps=%llu cycles=%llu r0=%u r1=%u r2=%u r3=%u pc=%08x ring=%08x trace", blocks, lean,
           blocks ? entries : 0ull, steps, cycles[0], g_cpu.R[0], g_cpu.R[1], g_cpu.R[2], g_cpu.R[3], g_cpu.R[15], ring_hash);
    for (unsigned i = 0; i < ticks && i < 256; ++i) printf(" %x", trace[i] & 0xff);
    printf(" fast=%llu\n", L.continued);
}
int main(void) { run(0, 0); run(1, 0); run(1, 1); return 0; }
'''


TIGHT_STUB = LEAN_STUB + r'''
#define NDS_ARM9 0u
extern uint32_t g_last_code_pc[2], g_arm9_itcm_code_limit, g_arm9_code_class_shift;
uint32_t runtime_code_cycles(uint32_t pc);
'''

# The lean model plus the tight runtime side: a watchdog sample every 4 steps (the
# runtime samples every 1024), an instruction limit, and step_end published at every
# arm point and after each runtime_insn_slow, exactly as rb_tight_publish does.
# The first store of the run requests an exit (as an MMIO write does). runtime_tick is
# the translator's inline add (the tight boundary folds it), so the retired trace is
# read from the ring at every turn end (a turn retires fewer than 32 instructions).
TIGHT_HARNESS = r'''
#include "runtime_arm.h"
#include "dev_region_lean.h"
Cpu g_cpu; uint64_t g_insn_count[2]; unsigned g_nds_active, g_insn_hook_armed = 1;
unsigned long long g_runtime_cycles; unsigned char g_nds_unwinding;
uint32_t g_last_code_pc[2], g_arm9_itcm_code_limit, g_arm9_code_class_shift;
IvaliceRegionLean ivalice_region_lean_v1;
#define L ivalice_region_lean_v1
static unsigned long long steps, thumb_steps, cycles[2], bound, entries, full_calls, samples, limit = 1000, yield_at = 1000000;
static IvaliceLeanTrace ring[32];
unsigned long long ivalice_tight_step_end;
unsigned long long* const ivalice_tight_steps = &steps;
unsigned long long* const ivalice_tight_thumb_steps = &thumb_steps;
unsigned long long* const ivalice_tight_cycles = cycles;
IvaliceLeanTrace* const ivalice_tight_trace = ring;
static int in_block, tight_on, stopped, yields; static unsigned ticks, writes; static uint32_t trace[256];
static void publish(void) {
    unsigned long long end = (steps + 3u) & ~3ull;
    if (end > limit) end = limit;
    ivalice_tight_step_end = tight_on && g_runtime_cycles < yield_at && cycles[0] < yield_at ? end : 0;
}
void runtime_insn_slow(void) {
    if (steps >= limit) printf("limit mismatch\n");
    if (!(steps & 3u)) ++samples;
    ring[steps & 31u].cpu = 0; ring[steps & 31u].pc = g_cpu.R[15]; ring[steps & 31u].thumb = (g_cpu.cpsr >> 5) & 1u;
    ++steps; if (g_cpu.cpsr & 32u) ++thumb_steps; g_nds_unwinding = 1;
    if (steps >= ivalice_tight_step_end) publish();
}
int runtime_unwinding(void) { return g_nds_unwinding; }
int runtime_should_yield(void) { if (g_runtime_cycles >= yield_at) ++yields; return 0; }
uint32_t runtime_code_cycles(uint32_t pc) { (void)pc; return 1u; }
uint32_t nds_code_numc(uint32_t pc, uint32_t k) { g_last_code_pc[0] = pc; return k & 0xFFu; }
void runtime_tick(uint32_t n) { g_runtime_cycles += n; }
void bus_write_u32(uint32_t a, uint32_t v) { (void)a; (void)v; if (++writes == 1) L.exit = 1; }
void runtime_dispatch_bad_entry(uint32_t pc) { printf("bad entry %08x\n", pc); }
void runtime_dispatch_with_exchange(uint32_t pc) { g_cpu.cpsr = (g_cpu.cpsr & ~32u) | ((pc & 1u) << 5); g_cpu.R[15] = pc & ~1u; }
void runtime_link_fallthrough(NdsLinkSlot* s) { (void)s; }
void runtime_unimplemented_op(const char* op, uint32_t pc) { printf("unimplemented %s %08x\n", op, pc); }
static void arm(void) { L.ok = (unsigned char)tight_on; L.cycle_limit = bound; publish(); }
static void commit(void) { if (g_runtime_cycles == cycles[0]) ++g_runtime_cycles; cycles[0] = g_runtime_cycles; }
int ivalice_block_continue(void) {
    ++full_calls;
    if (!in_block) return 0;
    if (steps != L.turn_steps + 1) printf("retirement mismatch\n");
    commit(); stopped = 1;
    if (L.exit) { L.exit = 0; return 0; }
    if (cycles[0] >= bound) return 0;
    stopped = 0; L.turn_steps = steps; g_nds_unwinding = 0; arm(); return 1;
}
void ivalice_block_leave(void) { stopped = 1; }
FUNCS
static void (*per_insn(uint32_t pc))(void) { switch (pc) { CASES default: return 0; } }
static void run(int blocks, int tight) {
    memset(&g_cpu, 0, sizeof(g_cpu)); g_cpu.R[15] = 0x02000000u; g_cpu.R[14] = 0x02000040u;
    memset(ring, 0, sizeof(ring)); memset(&L, 0, sizeof(L)); memset(g_insn_count, 0, sizeof(g_insn_count));
    L.steps = &steps; L.thumb_steps = &thumb_steps; L.cycles = cycles; L.trace = ring; L.step_limit = limit;
    steps = thumb_steps = cycles[0] = g_runtime_cycles = entries = full_calls = samples = 0; ticks = writes = 0; yields = 0;
    tight_on = tight; g_last_code_pc[0] = 0; ivalice_tight_step_end = 0;
    while (cycles[0] < 60) {
        void (*fn)(void) = blocks ? REGION_OF : per_insn(g_cpu.R[15]);
        if (!fn) fn = per_insn(g_cpu.R[15]);
        bound = cycles[0] + 13 < 60 ? cycles[0] + 13 : 60;
        g_runtime_cycles = cycles[0]; g_nds_unwinding = 0; in_block = blocks; L.turn_steps = steps; L.exit = 0; stopped = 0;
        if (blocks) { ++entries; arm(); } else publish();
        const unsigned long long first = steps;
        fn();
        L.ok = 0; in_block = 0;
        if (steps != L.turn_steps && steps != L.turn_steps + 1) printf("turn mismatch\n");
        if (!stopped && steps == L.turn_steps + 1) commit();
        if (steps - first >= 32) printf("turn too long for the ring\n");
        for (unsigned long long k = first; k < steps; ++k) trace[ticks++ & 255] = ring[k & 31u].pc;
    }
    unsigned ring_hash = 0;
    for (unsigned i = 0; i < 32; ++i) ring_hash = ring_hash * 31u + ring[i].pc + 7u * ring[i].thumb + 13u * ring[i].cpu;
    printf("%d %d entries=%llu steps=%llu insns=%llu thumb=%llu samples=%llu cycles=%llu r0=%u r1=%u r2=%u r3=%u r5=%u "
           "pc=%08x code_pc=%08x yields=%d ring=%08x trace", blocks, tight, blocks ? entries : 0ull, steps,
           (unsigned long long)g_insn_count[0], thumb_steps, samples, cycles[0], g_cpu.R[0], g_cpu.R[1], g_cpu.R[2],
           g_cpu.R[3], g_cpu.R[5], g_cpu.R[15], g_last_code_pc[0], yields, ring_hash);
    for (unsigned i = 0; i < ticks && i < 256; ++i) printf(" %x", trace[i] & 0xff);
    printf(" fast=%llu\n", L.continued);
}
int main(void) { run(0, 0); run(1, 0); run(1, 1); return 0; }
'''


TIGHT2_STUB = TIGHT_STUB + r'''
#define NDS_PROFILE_MEM_TIMING 1
uint32_t bus_read_u32(uint32_t a); uint16_t bus_read_u16(uint32_t a); uint8_t bus_read_u8(uint32_t a);
void bus_write_u16(uint32_t a, uint16_t v); void bus_write_u8(uint32_t a, uint8_t v);
uint32_t bus_read_u32_slow(uint32_t a); uint16_t bus_read_u16_slow(uint32_t a); uint8_t bus_read_u8_slow(uint32_t a);
void bus_write_u32_slow(uint32_t a, uint32_t v); void bus_write_u16_slow(uint32_t a, uint16_t v); void bus_write_u8_slow(uint32_t a, uint8_t v);
uint32_t runtime_mem_cycles(uint32_t a, uint32_t n, uint32_t seq); uint32_t arm9_refill_cycles(uint32_t target);
'''

# A model of read_bus/write_bus with the bus fast path (dev_bus_fast.inc): a page table
# [cpu][write][page] filled by the full path, host pages in swapped order (so a served
# page-crossing access would read the wrong bytes), the effects bus_fast_read/write have
# (last_bus_*, counts, slice writes, notes), per-byte full accesses, and MMIO, whose first
# store requests an exit. The DMA flag sends every access to the full path, which counts it.
BUS_MODEL = r'''
IvaliceBusFast ivalice_bus_fast_v1;
#define B ivalice_bus_fast_v1
uint8_t* ivalice_bus_fast_table[2][2][IVALICE_BUS_FAST_PAGES];
#define table ivalice_bus_fast_table
static uint8_t ram[0x2000]; static unsigned bus_mode;
static unsigned long long fast_reads, fast_writes, slice_writes, notes, full_reads, full_writes, dma_accesses, mmio_reads;
static uint32_t note_hash;
static uint8_t* host(uint32_t a) {
    if (a - 0x02100000u < 0x1000u) return ram + 0x1000u + (a - 0x02100000u);
    if (a - 0x02101000u < 0x1000u) return ram + (a - 0x02101000u);
    return 0;
}
static uint8_t* fast_at(unsigned w, uint32_t a, unsigned n) {
    if (!bus_mode || a >= 0x04000000u || (a & 0xfffu) + n > 0x1000u || B.dma) return 0;
    uint8_t** e = &table[0][w][a >> 12];
    if (!*e) *e = host(a & ~0xfffu) ? host(a & ~0xfffu) : (uint8_t*)1;
    return *e == (uint8_t*)1 ? 0 : *e + (a & 0xfffu);
}
static void note(uint8_t* p, unsigned n) { ++notes; note_hash = note_hash * 31u + (uint32_t)(p - ram) * 8u + n; }
static uint32_t read_bus(uint32_t a, unsigned n) {
    uint8_t* p = fast_at(0, a, n); uint32_t v = 0;
    B.last_address = a; B.last_width = n; B.last_write = 0; B.last_value = 0;
    if (p) { ++fast_reads; memcpy(&v, p, n); return v; }
    ++full_reads; if (B.dma) ++dma_accesses;
    if (!host(a)) return 0x1234u + (uint32_t)++mmio_reads;
    for (unsigned i = 0; i < n; ++i) v |= (uint32_t)*host(a + i) << (8 * i);
    return v;
}
static void write_bus(uint32_t a, uint32_t v, unsigned n) {
    uint8_t* p = fast_at(1, a, n);
    B.last_address = a; B.last_width = n; B.last_write = 1; B.last_value = v;
    if (p) { ++slice_writes; memcpy(p, &v, n); note(p, n); ++fast_writes; return; }
    ++full_writes; if (B.dma) ++dma_accesses;
    if (!host(a)) { if (++writes == 1) L.exit = 1; return; }
    ++slice_writes;
    for (unsigned i = 0; i < n; ++i) *host(a + i) = (uint8_t)(v >> (8 * i));
    note(host(a), 1); note(host(a + n - 1), 1);
}
/* The translator inline bus_* with empty fast windows: always the slow calls. */
uint32_t bus_read_u32_slow(uint32_t a) { return read_bus(a, 4); }
uint16_t bus_read_u16_slow(uint32_t a) { return (uint16_t)read_bus(a, 2); }
uint8_t bus_read_u8_slow(uint32_t a) { return (uint8_t)read_bus(a, 1); }
void bus_write_u32_slow(uint32_t a, uint32_t v) { write_bus(a, v, 4); }
void bus_write_u16_slow(uint32_t a, uint16_t v) { write_bus(a, v, 2); }
void bus_write_u8_slow(uint32_t a, uint8_t v) { write_bus(a, v, 1); }
uint32_t bus_read_u32(uint32_t a) { return read_bus(a, 4); }
uint16_t bus_read_u16(uint32_t a) { return (uint16_t)read_bus(a, 2); }
uint8_t bus_read_u8(uint32_t a) { return (uint8_t)read_bus(a, 1); }
void bus_write_u32(uint32_t a, uint32_t v) { write_bus(a, v, 4); }
void bus_write_u16(uint32_t a, uint16_t v) { write_bus(a, v, 2); }
void bus_write_u8(uint32_t a, uint8_t v) { write_bus(a, v, 1); }
uint32_t runtime_mem_cycles(uint32_t a, uint32_t n, uint32_t seq) { return ivalice_dev_mem_cycles(a, n, seq); }
uint32_t arm9_refill_cycles(uint32_t target) { return ivalice_dev_refill_cycles(target); }
static void bus_reset(unsigned mode, unsigned inline_on, unsigned dma) {
    memset(table, 0, sizeof(table)); memset(&B, 0, sizeof(B)); bus_mode = mode; B.on = inline_on; B.dma = dma;
    if (dma) for (unsigned w = 0; w < 2; ++w) {   /* pages remembered before the DMA started */
        table[0][w][0x02100u] = host(0x02100000u); table[0][w][0x02101u] = host(0x02101000u); }
    for (unsigned i = 0; i < sizeof(ram); ++i) ram[i] = (uint8_t)(i * 7u + 3u);
    fast_reads = fast_writes = slice_writes = notes = full_reads = full_writes = dma_accesses = mmio_reads = 0; note_hash = 0;
}
static void bus_print(void) {
    uint32_t h = 0; for (unsigned i = 0; i < sizeof(ram); ++i) h = h * 31u + ram[i];
    printf(" ram=%08x last=%08x/%u/%u/%08x reads=%llu writes=%llu full=%llu/%llu dma=%llu slice=%llu notes=%llu/%08x r6=%u r7=%u",
           h, B.last_address, B.last_width, B.last_write, B.last_value, fast_reads + B.reads, fast_writes, full_reads,
           full_writes, dma_accesses, slice_writes, notes, note_hash, g_cpu.R[6], g_cpu.R[7]);
}
'''
TIGHT2_HARNESS = (TIGHT_HARNESS
                  .replace('void bus_write_u32(uint32_t a, uint32_t v) { (void)a; (void)v; if (++writes == 1) L.exit = 1; }',
                           BUS_MODEL)
                  .replace('static void run(int blocks, int tight) {',
                           'static void run(int blocks, int tight, unsigned inline_on, unsigned dma) {')
                  .replace('tight_on = tight; g_last_code_pc[0] = 0;',
                           'bus_reset(1, inline_on, dma); tight_on = tight; g_last_code_pc[0] = 0;')
                  .replace('    printf(" fast=%llu\\n", L.continued);',
                           '    bus_print(); printf(" fast=%llu inline=%llu\\n", L.continued, B.reads);')
                  .replace('int main(void) { run(0, 0); run(1, 0); run(1, 1); return 0; }',
                           'int main(void) { run(0, 0, 1, 0); run(1, 0, 1, 0); run(1, 1, 1, 0); run(1, 1, 0, 0); '
                           'run(0, 0, 1, 1); run(1, 1, 1, 1); return 0; }'))
assert TIGHT2_HARNESS.count('bus_print(); printf') == 1 and 'run(1, 1, 1, 1)' in TIGHT2_HARNESS

# --tight4: the bus model with the runtime's store path effects made exact: the slice store
# count and flag in ivalice_bus_store_v1, gen_note_write with the runtime's write generations
# (dev_native_gen_bump) and code-write watch (dev_block_watch_hit; a hit is recorded, the
# second one requests an exit as a write to the running region's code does). Host pages are
# 4 KiB-aligned and in swapped order.
BUS_MODEL4 = (BUS_MODEL
              .replace('IvaliceBusFast ivalice_bus_fast_v1;',
                       '#include "dev_native_slice.h"\n#include "dev_block_watch.h"\nIvaliceBusFast ivalice_bus_fast_v1;\n'
                       'IvaliceBusStore ivalice_bus_store_v1;\n#define S ivalice_bus_store_v1\n'
                       'static DevNativeGenTable gens; static DevBlockWatch watch_table; static unsigned long long watch_hits;')
              .replace('static uint8_t ram[0x2000];', '_Alignas(4096) static uint8_t ram[0x2000];')
              .replace('static void note(uint8_t* p, unsigned n) { ++notes; note_hash = note_hash * 31u + (uint32_t)(p - ram) * 8u + n; }',
                       'static void rb_note_write(const uint8_t* first, const uint8_t* last) {\n'
                       '    const uint32_t hit = dev_block_watch_hit(&watch_table, first, last);\n'
                       '    if (!hit) return;\n'
                       '    ++notes; note_hash = note_hash * 31u + (uint32_t)(first - ram) * 8u + (uint32_t)(last - first) + hit;\n'
                       '    if (++watch_hits == 2) L.exit = 1;\n}\n'
                       'static void gen_note_write(const uint8_t* first, const uint8_t* last) {\n'
                       '    if (S.gen_on) dev_native_gen_bump(&gens, first, last); if (S.watch_on) rb_note_write(first, last); }\n'
                       'void ivalice_bus_store_watched(const uint8_t* first, const uint8_t* last) { rb_note_write(first, last); }')
              .replace('if (p) { ++slice_writes; memcpy(p, &v, n); note(p, n); ++fast_writes; return; }',
                       'if (p) { if (S.slice_live) ++S.slice_writes; memcpy(p, &v, n); gen_note_write(p, p + n - 1); ++fast_writes; return; }')
              .replace('    ++slice_writes;\n    for (unsigned i = 0; i < n; ++i) *host(a + i) = (uint8_t)(v >> (8 * i));\n'
                       '    note(host(a), 1); note(host(a + n - 1), 1);',
                       '    if (S.slice_live) ++S.slice_writes;\n    for (unsigned i = 0; i < n; ++i) *host(a + i) = (uint8_t)(v >> (8 * i));\n'
                       '    gen_note_write(host(a), host(a + n - 1));')
              .replace('if (!host(a)) { if (++writes == 1) L.exit = 1; return; }',
                       'if (!host(a)) { if (S.slice_live) ++S.slice_writes; if (++writes == 1) L.exit = 1; return; }')
              .replace('    fast_reads = fast_writes = slice_writes = notes',
                       '    memset(&S, 0, sizeof(S)); memset(&gens, 0, sizeof(gens)); memset(&watch_table, 0, sizeof(watch_table)); watch_hits = 0;\n'
                       '    S.slice_live = 1; S.gen_on = 1; S.gen = gens.gen; S.watch_on = 1; S.marked = watch_table.marked;\n'
                       '    dev_block_watch_mark(&watch_table, host(0x02100010u), host(0x02100013u), 0u);   /* code bytes of region 1 */\n'
                       '    dev_block_watch_mark(&watch_table, host(0x02100F04u), host(0x02100F05u), 1u);   /* region 2 */\n'
                       '    fast_reads = fast_writes = notes')
              .replace('h, B.last_address, B.last_width, B.last_write, B.last_value, fast_reads + B.reads, fast_writes, full_reads,\n'
                       '           full_writes, dma_accesses, slice_writes, notes, note_hash, g_cpu.R[6], g_cpu.R[7]);',
                       'h, B.last_address, B.last_width, B.last_write, B.last_value, fast_reads + B.reads, fast_writes + S.writes, full_reads,\n'
                       '           full_writes, dma_accesses, S.slice_writes, notes, note_hash, g_cpu.R[6], g_cpu.R[7]);\n'
                       '    uint32_t g = 0; for (unsigned i = 0; i < DEV_NATIVE_GEN_SLOTS; ++i) g += gens.gen[i];   /* slots are host addresses */\n'
                       '    printf(" gens=%u,%u,%u watch_hits=%llu", g, gens.gen[dev_native_gen_slot(ram)], gens.gen[dev_native_gen_slot(ram + 0x1000)],\n'
                       '           watch_hits);'))
assert BUS_MODEL4.count('S.slice_writes') == 4 and 'gens=%u' in BUS_MODEL4 and 'watch_hits == 2' in BUS_MODEL4
assert 'note(' not in BUS_MODEL4.replace('_note_write(', '')   # every note is the runtime's
TIGHT4_HARNESS = (TIGHT2_HARNESS.replace(BUS_MODEL, BUS_MODEL4)
                  .replace('    bus_print(); printf(" fast=%llu inline=%llu\\n", L.continued, B.reads);',
                           '    bus_print(); printf(" fast=%llu inline=%llu stores=%llu\\n", L.continued, B.reads, S.writes);'))
assert TIGHT4_HARNESS.count('stores=%llu') == 1 and BUS_MODEL4 in TIGHT4_HARNESS


def find_compiler():
    for cc in ('cc', 'gcc', 'clang'):
        if shutil.which(cc):
            return [cc, '-std=c11', '-O1', '-w', '-o']
    if os.name == 'nt' and shutil.which('cl'):
        return ['cl', '/nologo', '/std:c11', '/w', '/Fe']
    return None


class RegionBlocks(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.src = self.tmp / 'startup-authored'
        self.src.mkdir()
        (self.src / 'preparation.json').write_text(json.dumps({'block_bank': {'old': True}}))
        (self.src / 'profile.cmake').write_text(
            'set(dev_cpu0_extra_sources "${CMAKE_CURRENT_LIST_DIR}/copy_cpu0_7.c" "${CMAKE_CURRENT_LIST_DIR}/blocks_cpu0.c" '
            '"${CMAKE_CURRENT_LIST_DIR}/blocks_cpu0_rows.c")\n')
        (self.src / 'private_main.c').write_text(
            '#include "extra_banks.inc"\nint main(void){private_bind_banks(&p);'
            'p.blocks[0]=(DevBlockBank){g_dispatch_blocks_cpu0,g_block_verified_blocks_cpu0,g_dispatch_blocks_cpu0_len};}\n')
        self.counts = self.tmp / 'counts.txt'
        self.counts.write_text('\n'.join(write_bank(self.src)) + '\n')
        self.out = self.tmp / 'startup-derived'

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def derive(self, *extra):
        tool.main(['--package', str(self.src), '--out', str(self.out), '--counts', str(self.counts), '--coverage', '1.0', *extra])
        return json.loads((self.out / 'region-bank.json').read_text())

    def test_dispatch_filter_preserves_variants_and_shared_bytes(self):
        table = self.src / 'test_dispatch.c'
        table.write_text("""static const uint8_t g_validation_one_bytes[] = {
    0x00u,0xFFu,
    0xA2u,0x13u,
};
static const NdsStaticValidation g_validation_one = {0x02000000u, 4u, g_validation_one_bytes, 0, 0u};
static const NdsStaticValidation g_validation_two = {0x02000010u, 4u, g_validation_one_bytes, 0, 1u};
    {0x02000000u, 0u, first, &g_validation_one},
    {0x02000000u, 1u, thumb, &g_validation_one},
    {0x02000000u, 0u, other, &g_validation_two},
    {0x02000004u, 0u, unused, &g_validation_one},
""")
        digest = tool.fnv(bytes([0, 255, 162, 19]))
        rows = [((BASE, 0, BASE, 4, 0, digest), 'first'),
                ((BASE, 1, BASE, 4, 0, digest), 'thumb'),
                ((BASE, 0, BASE + 16, 4, 1, digest), 'other'),
                ((BASE + 4, 0, BASE, 4, 0, digest), 'unused')]
        self.assertEqual(tool.read_dispatch(table), rows)
        self.assertEqual(tool.read_dispatch(table, {(BASE, 0)}), [rows[0], rows[2]])
        self.assertEqual(tool.read_dispatch(table, set()), [])

    def test_wanted_bodies_multiple_chunks(self):
        bank = self.src / 'long.c'
        # A selected body crosses several reads, ends at the boundary,
        # and is immediately followed by a second selected function.
        header = 'void first(void) {\n'
        line = ' ' * (3 * 1024 * 1024 - len(header) - 2)
        bank.write_bytes((header + line + '\n}\nvoid second(void) {\n    done();\n}').encode())
        self.assertEqual(tool.wanted_bodies(bank, {'first', 'second'}),
                         {'first': [line], 'second': ['    done();']})
        bank.write_bytes((header + line).encode())
        self.assertEqual(tool.wanted_bodies(bank, {'first'}), {})

    def test_wanted_bodies_boundaries(self):
        bank = self.src / 'boundary.c'
        header = 'void chosen(void) {'
        expected = {'chosen': ['    if (x) {', '    }', '', '    return;'], 'last': []}
        body = '\n'.join([header, *expected['chosen'], '}', 'void last(void) {', '}'])
        # Split the declaration prefix, name, body, and closing delimiter
        # across the 1 MiB read boundary. The last brace has no newline.
        for cut in (1, 5, 11, len(header), body.index('\n}\n') + 1, body.index('\n}\n') + 2):
            preamble = 'void ignored(void) {\n}\n'
            text = preamble + ' ' * (1024 * 1024 - cut - len(preamble) - 1) + '\n' + body
            bank.write_bytes(text.encode())
            self.assertEqual(tool.wanted_bodies(bank, set(expected) | {'absent'}), expected)
        for newline in ('\n', '\r\n', '\r'):
            bank.write_bytes(body.replace('\n', newline).encode())
            self.assertEqual(tool.wanted_bodies(bank, set(expected)), expected)
        bank.write_text(header + '\n    incomplete;')
        self.assertEqual(tool.wanted_bodies(bank, {'chosen'}), {})

    def test_package_rows_and_code(self):
        receipt = self.derive()
        self.assertEqual(receipt['regions'], 2)           # authored loop + copy-bank pair
        self.assertEqual(receipt['rows'], 8)
        self.assertEqual(receipt['unmatched_instructions'], 5)
        self.assertEqual(receipt['covered_fraction'], (receipt['counted_instructions'] - 5) / receipt['counted_instructions'])
        rows = (self.out / 'regions_cpu0_rows.c').read_text()
        self.assertIn('{0x02000000u, 0u, regions_cpu0_0, 0},', rows)
        self.assertIn('{0x02000044u, 0u, regions_cpu0_1, 0},', rows)
        self.assertIn('    authored_cpu0_dev_200000c_arm,', rows)
        self.assertIn('    copy_cpu0_7_dev_2000044_arm,', rows)
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('case 0x0200000Cu: goto L_0200000C;', code)
        self.assertIn('default: ivalice_block_leave(); return;', code)
        # Conditional backward branch: both exits are direct; bx lr uses the dispatch.
        self.assertIn('        if (runtime_unwinding() && !ivalice_block_continue()) return;\n        goto L_02000004;', code)
        self.assertIn('    if (runtime_unwinding() && !ivalice_block_continue()) return;\n    goto L_02000010;', code)
        bx = code[code.index('L_02000014: {'):]
        self.assertIn('goto D_0;', bx[:bx.index('}')])
        # Dead code after the check is not copied.
        self.assertNotIn('static NdsLinkSlot', code)
        self.assertNotIn('runtime_link_fallthrough', code)
        self.assertEqual(receipt['jumps'], {'direct': 8, 'dispatched': 1})
        profile = (self.out / 'profile.cmake').read_text()
        self.assertNotIn('blocks_cpu0', profile)
        self.assertIn('regions_cpu0_00.c', profile)
        self.assertIn('regions_cpu0_rows.c', profile)
        main_c = (self.out / 'private_main.c').read_text()
        self.assertNotIn('g_dispatch_blocks_cpu0,', main_c)
        self.assertIn('p.blocks[0]=(DevBlockBank){g_dispatch_regions_cpu0,g_block_verified_regions_cpu0,g_dispatch_regions_cpu0_len};', main_c)
        prep = json.loads((self.out / 'preparation.json').read_text())
        self.assertNotIn('block_bank', prep)
        self.assertEqual(prep['region_bank']['rows'], 8)

    def test_arm7_regions(self):
        """ARM7 rows become regions_cpu1 in the ARM7 source list and bind p.blocks[1]."""
        base7 = 0x03800000
        lines, rows = ['#include "runtime_arm.h"'], []
        for i in range(3):
            name, text = insn('authored_cpu1', base7 + 4 * i, 'mov r%d,#%d' % (i, i), ['g_cpu.R[%d] = %du;' % (i, i)],
                              [(None, const(base7 + 4 * i + 4))])
            lines += text
            rows.append((base7 + 4 * i, name, bytes([i, 0x20, 0xA0, 0xE3])))
        (self.src / 'authored_cpu1.c').write_text('\n'.join(lines) + '\n')
        text = ['#include "runtime_arm.h"']
        counts = []
        for i, (pc, name, data) in enumerate(rows):
            v = 'g_validation_authored_cpu1__%d' % i
            text += ['static const uint8_t %s_bytes[] = {' % v, '    ' + ','.join('0x%02Xu' % b for b in data) + ',', '};',
                     'static const NdsStaticValidation %s = {0x%08Xu, 4u, %s_bytes, 0, 0u};' % (v, pc, v)]
            counts.append('1 %08x 0 %d 0 %08x 4 0 %08x' % (pc, 50 + i, pc, tool.fnv(data)))
        text += ['const NdsDispatchEntry g_dispatch_authored_cpu1[] = {']
        text += ['    {0x%08Xu, 0u, %s, &g_validation_authored_cpu1__%d},' % (pc, name, i) for i, (pc, name, _) in enumerate(rows)]
        text += ['};']
        (self.src / 'authored_cpu1_dispatch.c').write_text('\n'.join(text) + '\n')
        (self.src / 'profile.cmake').write_text((self.src / 'profile.cmake').read_text() + 'set(dev_cpu1_extra_sources )\n')
        self.counts.write_text(self.counts.read_text() + '\n'.join(counts) + '\n')
        receipt = self.derive()
        self.assertEqual(receipt['cpus']['0']['rows'], 8)
        self.assertEqual(receipt['cpus']['1']['rows'], 3)
        self.assertEqual(receipt['cpus']['1']['regions'], 1)
        self.assertEqual(receipt['cpus']['1']['unmatched_instructions'], 999)   # the unmatched ARM7 row above
        code = (self.out / 'regions_cpu1_00.c').read_text()
        self.assertIn('void regions_cpu1_0(void) {', code)
        self.assertIn('goto L_03800004;', code)
        profile = (self.out / 'profile.cmake').read_text()
        cpu1_list = profile[profile.index('set(dev_cpu1_extra_sources'):]
        self.assertIn('regions_cpu1_00.c', cpu1_list)
        self.assertIn('regions_cpu1_rows.c', cpu1_list)
        cpu0_list = profile[profile.index('set(dev_cpu0_extra_sources'):profile.index('set(dev_cpu1_extra_sources')]
        self.assertNotIn('regions_cpu1', cpu0_list)
        main_c = (self.out / 'private_main.c').read_text()
        self.assertIn('p.blocks[1]=(DevBlockBank){g_dispatch_regions_cpu1,g_block_verified_regions_cpu1,g_dispatch_regions_cpu1_len};', main_c)
        self.assertIn('p.blocks[0]=(DevBlockBank){g_dispatch_regions_cpu0,', main_c)

    def test_gap_and_size_split_regions(self):
        receipt = self.derive('--max-rows', '3')
        self.assertEqual(receipt['regions'], 3)              # 6 authored rows -> 3 + 3, plus the copy pair
        self.assertEqual(receipt['rows'], 8)

    def test_merge_banks_one_region(self):
        """--merge-banks: the authored loop and the copy-bank pair 0x2C bytes later form one region;
        each row keeps the function (and so the validation) of its own bank."""
        receipt = self.derive('--merge-banks')
        self.assertEqual(receipt['regions'], 1)
        self.assertEqual(receipt['rows'], 8)
        self.assertEqual(receipt['codegen'], 'plain+merge')
        rows = (self.out / 'regions_cpu0_rows.c').read_text()
        self.assertIn('{0x02000000u, 0u, regions_cpu0_0, 0},', rows)
        self.assertIn('{0x02000044u, 0u, regions_cpu0_0, 0},', rows)
        self.assertIn('    authored_cpu0_dev_200000c_arm,', rows)
        self.assertIn('    copy_cpu0_7_dev_2000044_arm,', rows)
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('authored_cpu0+copy_cpu0_7 arm 0x02000000..0x02000044, 8 instructions', code)
        self.assertIn('case 0x02000040u: goto L_02000040;', code)
        self.assertNotIn('regions_cpu0_1', rows + code)
        # Same copied statements as the default regions, only in one function.
        out2 = self.tmp / 'startup-derived-2'
        tool.main(['--package', str(self.src), '--out', str(out2), '--counts', str(self.counts), '--coverage', '1.0'])
        default = (out2 / 'regions_cpu0_00.c').read_text()
        skip = ('D_', 'case ', 'default: ivalice_block_leave', 'switch (g_cpu.R[15]')
        body = lambda text: sorted(l for l in text.splitlines() if l.startswith('    ') and l != '    }' and not any(k in l for k in skip))
        self.assertEqual(body(code), body(default))

    def test_merge_banks_snapshot_split(self):
        """--merge-banks starts a new region where a bank's memory snapshot (.bin at the .toml
        load address) shows other bytes than a row of the region was translated from."""
        def snapshot(bad_offset):
            image = bytearray(0x48)
            for _, off, *_ in PROGRAM:
                image[off:off + 4] = bytes([off, 0x10, 0xA0, 0xE3])
            if bad_offset is not None:
                image[bad_offset] ^= 0xFF
            (self.src / 'copy_cpu0_7.bin').write_bytes(bytes(image))
            (self.src / 'copy_cpu0_7.toml').write_text('[program]\nload_address=%d\nsize=%d\n' % (BASE, len(image)))
        snapshot(None)
        self.assertEqual(self.derive('--merge-banks')['regions'], 1)    # snapshot agrees: one region
        shutil.rmtree(self.out)
        snapshot(0x08)
        receipt = self.derive('--merge-banks')                          # authored row 0x08 disagrees
        self.assertEqual(receipt['regions'], 2)
        rows = (self.out / 'regions_cpu0_rows.c').read_text()
        self.assertIn('{0x02000014u, 0u, regions_cpu0_0, 0},', rows)
        self.assertIn('{0x02000040u, 0u, regions_cpu0_1, 0},', rows)

    def hole_program(self):
        """PROGRAM with the loop's 0x08 row translated into the copy bank: by default it is a hole."""
        program = [('copy_cpu0_7',) + x[1:] if x[1] == 0x08 else x for x in PROGRAM]
        self.counts.write_text('\n'.join(write_bank(self.src, program)) + '\n')
        return program

    def test_fill_holes(self):
        """--fill-holes puts a row of another bank that lies inside a chosen region's span into
        that region; spans and the other regions stay as chosen by default."""
        self.hole_program()
        default = self.derive()
        rows = (self.out / 'regions_cpu0_rows.c').read_text()
        self.assertNotIn('{0x02000008u,', rows)                   # the hole
        self.assertEqual(default['regions'], 1)
        shutil.rmtree(self.out)
        receipt = self.derive('--fill-holes')
        self.assertEqual(receipt['regions'], 1)
        self.assertEqual(receipt['rows'], default['rows'] + 1)
        self.assertEqual(receipt['codegen'], 'plain+fill')
        self.assertEqual(receipt['covered_instructions'], default['covered_instructions'] + receipt['filled_instructions'])
        rows = (self.out / 'regions_cpu0_rows.c').read_text()
        self.assertIn('{0x02000008u, 0u, regions_cpu0_0, 0},', rows)
        self.assertIn('    copy_cpu0_7_dev_2000008_arm,', rows)
        self.assertNotIn('{0x02000040u,', rows)                   # outside the span: not added
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('authored_cpu0+copy_cpu0_7 arm 0x02000000..0x02000014', code)
        with self.assertRaises(SystemExit):
            tool.main(['--package', str(self.src), '--out', str(self.tmp / 'x'), '--counts', str(self.counts),
                       '--fill-holes', '--merge-banks'])

    def test_fill_holes_execution_matches(self):
        program = self.hole_program()
        self.run_execution(['--fill-holes'], '(g_cpu.R[15] < 0x02000040u ? regions_cpu0_0 : 0)',
                           ['void regions_cpu0_0(void);'], program)

    def test_join_branches(self):
        """--join-branches: the copy-bank pair at 0x40 is a separate region by default (bank) and
        far region; bx lr is not a constant branch, so nothing joins; with the pair's branch target
        pointing into the loop region they join (one region, same rows)."""
        default = self.derive()
        shutil.rmtree(self.out)
        same = self.derive('--join-branches', '4096')
        self.assertEqual((same['regions'], same['rows'], same['joined_regions']), (default['regions'], default['rows'], 0))
        shutil.rmtree(self.out)
        program = [x if x[1] != 0x44 else (x[0], x[1], 'b 0x02000000', [], [(None, const(BASE))]) for x in PROGRAM]
        self.counts.write_text('\n'.join(write_bank(self.src, program)) + '\n')
        default = self.derive()
        shutil.rmtree(self.out)
        joined = self.derive('--join-branches', '4096')
        self.assertEqual(default['regions'], 2)
        self.assertEqual((joined['regions'], joined['rows'], joined['joined_regions']), (1, default['rows'], 1))
        self.assertEqual(joined['covered_instructions'], default['covered_instructions'])
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('authored_cpu0+copy_cpu0_7 arm 0x02000000..0x02000044', code)
        self.assertIn('goto L_02000000;', code[code.index('L_02000044: {'):])   # the join's branch is now direct
        shutil.rmtree(self.out)
        self.assertEqual(self.derive('--join-branches', '16')['regions'], 2)      # too far apart
        with self.assertRaises(SystemExit):
            tool.main(['--package', str(self.src), '--out', str(self.tmp / 'x'), '--counts', str(self.counts),
                       '--join-branches', '64', '--merge-banks'])

    def test_join_branches_execution_matches(self):
        program = [x if x[1] != 0x44 else (x[0], x[1], 'b 0x02000000', [], [(None, const(BASE))]) for x in PROGRAM]
        self.counts.write_text('\n'.join(write_bank(self.src, program)) + '\n')
        self.run_execution(['--join-branches', '4096'], 'regions_cpu0_0', ['void regions_cpu0_0(void);'], program,
                           'r0=5 r1=30 r2=30 r3=7')   # bx lr -> 0x40, then b 0x02000000 runs the loop again

    def test_merge_banks_execution_matches(self):
        """A merged region (bx lr lands on the copy-bank row inside the same region) retires
        the same trace and ends in the same state as per-instruction code."""
        self.run_execution(['--merge-banks'], 'regions_cpu0_0', ['void regions_cpu0_0(void);'])

    def test_execution_matches_per_instruction(self):
        self.run_execution([], '(g_cpu.R[15] < 0x02000040u ? regions_cpu0_0 : regions_cpu0_1)',
                           ['void regions_cpu0_0(void);', 'void regions_cpu0_1(void);'])

    def run_execution(self, options, region_of, region_funcs, program=PROGRAM, expect='r0=5 r1=15 r2=15 r3=7'):
        command = find_compiler()
        if command is None:
            self.skipTest('no C compiler')
        self.derive(*options)
        work = self.tmp / 'run'
        work.mkdir()
        (work / 'runtime_arm.h').write_text(STUB)
        funcs, cases = [], []
        for bank, off, *_ in program:
            funcs.append('void %s_dev_%x_arm(void);' % (bank, BASE + off))
            cases.append('case 0x%08Xu: return %s_dev_%x_arm;' % (BASE + off, bank, BASE + off))
        funcs += region_funcs
        (work / 'harness.c').write_text(HARNESS.replace('FUNCS', '\n'.join(funcs)).replace('CASES', ' '.join(cases))
                                        .replace('REGION_OF', region_of))
        sources = [str(work / 'harness.c'), str(self.out / 'regions_cpu0_00.c'),
                   str(self.src / 'authored_cpu0.c'), str(self.src / 'copy_cpu0_7.c')]
        exe = str(work / 'harness.exe')
        if command[0] == 'cl':
            build = command[:-1] + ['/I', str(work), '/Fe' + exe, '/Fo' + str(work) + '\\'] + sources
        else:
            build = command + [exe, '-I', str(work)] + sources
        subprocess.run(build, check=True, capture_output=True, cwd=str(work))
        lines = subprocess.run([exe], check=True, capture_output=True, text=True).stdout.split('\n')
        per, blocks = lines[0], lines[1]
        self.assertTrue(per.startswith('0 steps=40'), per)
        self.assertEqual(per[1:], blocks[1:])               # identical trace and final state
        self.assertIn(expect, per)
        self.assertNotIn('unimplemented', '\n'.join(lines))


    def test_lean_code(self):
        receipt = self.derive('--lean')
        self.assertEqual(receipt['codegen'], 'lean')
        # bx lr calls runtime_dispatch_with_exchange, which the lean promise does not cover.
        self.assertEqual(receipt['cpus']['0']['lean'], {'lean_boundaries': 8, 'full_boundaries': 1})
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('#define IVALICE_REGION_LEAN_CODE 1', code)
        self.assertIn('IVALICE_LEAN_INLINE int ivalice_lean_continue(void) {', code)
        self.assertNotIn('runtime_insn_slow();\n', code[code.index('void regions_cpu0_0(void)'):])
        body = code[code.index('void regions_cpu0_0(void)'):]
        self.assertEqual(body.count('if (g_insn_hook_armed) ivalice_lean_pre();'), 8)
        self.assertIn('        if (runtime_unwinding() && !ivalice_lean_continue()) return;\n        goto L_02000004;', code)
        bx = code[code.index('L_02000014: {'):]
        self.assertIn('if (runtime_unwinding() && !ivalice_block_continue()) return;\n    goto D_0;', bx[:bx.index('}')])
        plain = tool.lean_safe(['    g_cpu.cpsr |= CPSR_T_BIT;', '    x = bus_read_u32(a); /* call(1) */'])
        self.assertTrue(plain)
        self.assertFalse(tool.lean_safe(['    g_cpu.cpsr = (g_cpu.cpsr & ~0x000000FFu) | (_v & 0x000000FFu);']))
        self.assertFalse(tool.lean_safe(['    runtime_msr_cpsr(_v, 9u);']))
        self.assertFalse(tool.lean_safe(['    runtime_coproc_write(15u, 0u, 7u, 0u, 4u, 0u);']))

    def compile_run(self, stub, harness, shard_edit=None, name='run'):
        """Build the harness with the derived region shard and the per-instruction banks; stdout.
        shard_edit(text) -> text changes a copy of the region shard (mutation checks)."""
        command = find_compiler()
        work = self.tmp / name
        work.mkdir()
        shard = self.out / 'regions_cpu0_00.c'
        if shard_edit:
            shard = work / 'regions_cpu0_00.c'
            original = (self.out / 'regions_cpu0_00.c').read_text()
            edited = shard_edit(original)
            assert edited != original, 'mutation did not apply'
            shard.write_text(edited)
        (work / 'runtime_arm.h').write_text(stub)
        shutil.copy(tool.LEAN_HEADER, work / 'dev_region_lean.h')
        for header in ('dev_native_slice.h', 'dev_block_watch.h'):   # pure runtime headers (--tight4 model)
            shutil.copy(tool.LEAN_HEADER.parent / header, work / header)
        funcs, cases = [], []
        for bank, off, *_ in PROGRAM:
            funcs.append('void %s_dev_%x_arm(void);' % (bank, BASE + off))
            cases.append('case 0x%08Xu: return %s_dev_%x_arm;' % (BASE + off, bank, BASE + off))
        funcs += ['void regions_cpu0_0(void);', 'void regions_cpu0_1(void);']
        region_of = '(g_cpu.R[15] < 0x02000040u ? regions_cpu0_0 : regions_cpu0_1)'
        (work / 'harness.c').write_text(harness.replace('FUNCS', '\n'.join(funcs)).replace('CASES', ' '.join(cases))
                                        .replace('REGION_OF', region_of))
        sources = [str(work / 'harness.c'), str(shard),
                   str(self.src / 'authored_cpu0.c'), str(self.src / 'copy_cpu0_7.c')]
        exe = str(work / 'harness.exe')
        if command[0] == 'cl':
            build = command[:-1] + ['/I', str(work), '/Fe' + exe, '/Fo' + str(work) + '\\'] + sources
        else:
            build = command + [exe, '-I', str(work)] + sources
        subprocess.run(build, check=True, capture_output=True, cwd=str(work))
        return subprocess.run([exe], check=True, capture_output=True, text=True).stdout

    def test_tight2_code(self):
        write_bank(self.src, PROGRAM2)
        receipt = self.derive('--tight2')
        self.assertEqual(receipt['codegen'], 'tight2')
        self.assertEqual(receipt['cpus']['0']['tight'], {'tight_prologues': 8, 'lean_prologues': 0, 'tight_boundaries': 8})
        self.assertEqual(receipt['cpus']['0']['tight2_calls'], {
            'arm9_refill_cycles': 1, 'bus_read_u16': 1, 'bus_read_u32': 2, 'bus_read_u8': 1, 'bus_write_u16': 1,
            'bus_write_u32': 2, 'bus_write_u8': 1, 'runtime_mem_cycles': 1})
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('#define IVALICE_REGION_TIGHT_CODE 1\n#define IVALICE_REGION_TIGHT2_CODE 1', code)
        body = code[code.index('void regions_cpu0_0(void)'):]
        self.assertIn('    g_cpu.R[6] += ivalice_bus_read32(0x02100FFAu + g_cpu.R[0]);', body)
        self.assertIn('    bus_write_u32_slow(0x02100F00u + (g_cpu.R[0] << 2), g_cpu.R[6] ^ g_cpu.R[1]);', body)
        self.assertIn('ivalice_bus_read8(0x02101000u + g_cpu.R[0]) + ivalice_bus_read16(0x02100F00u) + '
                      'ivalice_bus_read32(0x04000100u);', body)
        self.assertIn('    g_cpu.R[5] += ivalice_dev_mem_cycles(0x02100000u, 4u, 0u) + ivalice_dev_refill_cycles(0x02000008u);', body)
        self.assertIn('    bus_write_u32_slow(0x04000000u, g_cpu.R[2]);', body)   # stores: the call bus_write_u32 ends in
        for call in tool.TIGHT2_CALLS:                                          # no original call is left
            self.assertNotRegex(body, r'\b%s\(' % call)
        self.assertEqual(tool.tight2_rewrite('    /* bus_read_u32(x) */', {}), '    /* bus_read_u32(x) */')
        self.assertEqual(tool.tight2_rewrite('    y = bus_read_u32_slow(x);', {}), '    y = bus_read_u32_slow(x);')

    def test_tight2_execution_matches(self):
        if find_compiler() is None:
            self.skipTest('no C compiler')
        write_bank(self.src, PROGRAM2)
        self.derive('--tight2')
        out = self.compile_run(TIGHT2_STUB, TIGHT2_HARNESS)
        if os.environ.get('SHOW_LEAN_RUN'):
            print(out)
        self.assertNotIn('mismatch', out)
        self.assertNotIn('unimplemented', out)
        per, plain, tight2, inline_off, per_dma, tight2_dma = out.split('\n')[:6]
        state = lambda line: line.split('steps=')[1].split(' fast=')[0]
        stops = lambda line: line.split(' fast=')[0][4:]
        inline = lambda line: int(line.split(' inline=')[1])
        self.assertTrue(per.startswith('0 0 entries=0 steps='), per)
        # Same trace, counters, ring, clock, registers, memory, last_bus_*, counts and notes.
        self.assertEqual(state(per), state(plain))
        self.assertEqual(state(plain), state(tight2))
        self.assertEqual(state(tight2), state(inline_off))
        self.assertEqual(state(per_dma), state(tight2_dma))
        # Same stop boundaries with the fast and inline paths on and off.
        self.assertEqual(stops(plain), stops(tight2))
        self.assertEqual(stops(tight2), stops(inline_off))
        self.assertGreater(inline(tight2), 5)                  # the inline loads were used
        self.assertEqual(inline(plain), inline(tight2))       # independent of the tight fast paths
        self.assertEqual(inline(inline_off), 0)
        self.assertEqual(inline(tight2_dma), 0)               # DMA: every access takes the full path
        self.assertNotIn('full=0/', per)                      # page-crossing and MMIO accesses ran
        self.assertIn(' dma=0 ', per)
        self.assertNotIn(' dma=0 ', per_dma)
        self.assertGreater(int(tight2.split(' fast=')[1].split()[0]), 10)
        # Mutations of the generated inline code are caught.
        mutations = {
            'page bound': lambda s: s.replace('(a & 0xfffu) + n <= 0x1000u', '(a & 0xfffu) + n <= 0x1003u'),
            'read count': lambda s: s.replace('B->last_value = 0u; ++B->reads;', 'B->last_value = 0u;'),
            'dma check': lambda s: s.replace('if (B->on && !B->dma && a', 'if (B->on && a'),
            'timing constant': lambda s: s.replace('(void)a; (void)n; (void)seq; return 1u;',
                                                   '(void)a; (void)n; (void)seq; return 2u;'),
        }
        for i, (what, edit) in enumerate(mutations.items()):
            bad = self.compile_run(TIGHT2_STUB, TIGHT2_HARNESS, shard_edit=edit, name='mutant%d' % i).split('\n')
            self.assertTrue(state(bad[2]) != state(per) or state(bad[5]) != state(per_dma), what)

    def test_cold_flags_code(self):
        write_bank(self.src, PROGRAM5)
        receipt = self.derive('--tight2', '--cold', '--flags')
        self.assertEqual(receipt['codegen'], 'tight2+cold+flags')
        cpu = receipt['cpus']['0']
        self.assertEqual(cpu['flag_calls'], {'arm_set_nz': 1, 'arm_set_nzc_logic': 1, 'arm_set_nzcv_adc': 1,
                                             'arm_set_nzcv_add': 1, 'arm_set_nzcv_sbc': 1, 'arm_set_nzcv_sub': 1})
        self.assertGreater(cpu['cold']['cold_prologues'], 0)
        self.assertEqual(cpu['cold']['cold_boundaries'], cpu['tight']['tight_boundaries'])
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('#define IVALICE_REGION_TIGHT2_CODE 1\n#define IVALICE_REGION_COLD_CODE 1', code)
        body = code[code.index('void regions_cpu0_0(void)'):]
        self.assertIn('    ivalice_dev_set_nzcv_sub(g_cpu.R[0], 3u, g_cpu.R[0] - 3u);', body)
        statements = [l for l in body.split('\n') if not l.lstrip().startswith('/*')]
        self.assertFalse([l for l in statements if 'arm_set_' in l])
        self.assertIn('else { const uint64_t _cold = ivalice_cold_pre(0x02000008u, NDS_ARM9_CODE_K(0x02000008u, 0)); '
                      'if (_cold >> 32) return; _code_02000008 = (uint32_t)_cold; }', body)
        self.assertIn('if (!ivalice_tight_continue(_tick) && !ivalice_cold_continue(_tick)) return; }', body)
        self.assertNotIn('runtime_tick(_tick)', body)
        # Undoing the two rewrites gives exactly the tight2 shard of the same bank.
        other = self.tmp / 'startup-tight2'
        tool.main(['--package', str(self.src), '--out', str(other), '--counts', str(self.counts), '--coverage', '1.0', '--tight2'])
        t2 = (other / 'regions_cpu0_00.c').read_text()
        t2 = t2[t2.index('void regions_cpu0_0(void)'):]
        for old, new in tool.FLAG_CALLS.items():
            body = body.replace(new + '(', old + '(')
        body = re.sub(r'else \{ const uint64_t _cold = ivalice_cold_pre\((0x[0-9A-F]{8}u), (NDS_ARM9_CODE_K\(0x[0-9A-F]{8}u, [01]\))\); '
                      r'if \(_cold >> 32\) return; (_code_[0-9A-F]{8}) = \(uint32_t\)_cold; \}',
                      lambda m: 'else { if (runtime_should_yield()) return; ++g_insn_count[g_nds_active]; if (g_insn_hook_armed) '
                                'runtime_insn_slow(); %s = nds_code_numc(%s, %s); }' % (m.group(3), m.group(1), m.group(2)), body)
        body = body.replace(tool.COLD_CONTINUE_NEW, tool.COLD_CONTINUE_OLD)
        self.assertEqual(body, t2)
        with self.assertRaises(SystemExit):
            tool.main(['--package', str(self.src), '--out', str(self.tmp / 'x'), '--counts', str(self.counts), '--cold'])

    def test_cold_flags_execution_matches(self):
        """tight2 and tight2+cold+flags regions print the same run reports (stops, fast
        continues, trace, ring, counters, clock, registers incl. r5, which folds every flag
        result in, memory, bus state); two mutations of the new code are visible."""
        if find_compiler() is None:
            self.skipTest('no C compiler')
        write_bank(self.src, PROGRAM5)
        stub, harness = TIGHT2_STUB + FLAGS_DECLS, TIGHT2_HARNESS + FLAGS_DEFS
        self.derive('--tight2')
        t2 = self.compile_run(stub, harness, name='t2')
        shutil.rmtree(self.out)
        self.derive('--tight2', '--cold', '--flags')
        cf = self.compile_run(stub, harness, name='cf')
        if os.environ.get('SHOW_LEAN_RUN'):
            print(t2, cf, sep='\n')
        self.assertNotIn('mismatch', cf)
        self.assertNotIn('unimplemented', cf)
        self.assertEqual(t2, cf)
        per, plain, tight2 = cf.split('\n')[:3]
        state = lambda line: line.split('steps=')[1].split(' fast=')[0]
        self.assertEqual(state(per), state(tight2))
        self.assertGreater(int(tight2.split(' fast=')[1].split()[0]), 10)   # fast paths used
        # A wrong flag is visible: one changed updater changes the printed state.
        bad = self.compile_run(stub, harness, name='bad', shard_edit=lambda t: t.replace(
            'ivalice_dev_set_nzcv_sub(g_cpu.R[0], 3u, g_cpu.R[0] - 3u);', 'ivalice_dev_set_nzcv_sub(g_cpu.R[0], 3u, g_cpu.R[0] - 2u);'))
        self.assertNotEqual(bad.split('\n')[2], tight2)
        # A cold prologue that skips its count is visible too (so the cold paths ran).
        bad = self.compile_run(stub, harness, name='bad2', shard_edit=lambda t: t.replace(
            '    ++g_insn_count[g_nds_active];\n    if (g_insn_hook_armed) runtime_insn_slow();\n    return nds_code_numc(pc, k);',
            '    if (g_insn_hook_armed) runtime_insn_slow();\n    return nds_code_numc(pc, k);'))
        self.assertNotEqual(bad.split('\n')[2], tight2)

    def test_tight4_code(self):
        write_bank(self.src, PROGRAM4)
        receipt = self.derive('--tight4')
        self.assertEqual(receipt['codegen'], 'tight4')
        self.assertEqual(receipt['cpus']['0']['tight4_stores'], {'bus_write_u32_slow': 2, 'bus_write_u8_slow': 1, 'kept': 3})
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('#define IVALICE_REGION_TIGHT2_CODE 1\n#define IVALICE_REGION_TIGHT4_CODE 1', code)
        body = code[code.index('void regions_cpu0_0(void)'):]
        self.assertIn('    ivalice_bus_write32(0x02100FF6u + (g_cpu.R[0] << 1), g_cpu.R[0] * 0x01010101u);', body)
        self.assertIn('    ivalice_bus_write8(0x02100010u + g_cpu.R[0], (uint8_t)(g_cpu.R[0] + 0x21u));', body)
        self.assertIn('    ivalice_bus_write32(0x04000000u, g_cpu.R[2]);', body)   # MMIO: the inline check, then the call
        self.assertIn('    bus_write_u32_slow(0x02100F00u + (g_cpu.R[0] << 2), g_cpu.R[6] ^ g_cpu.R[1]);', body)   # 3 stores: kept
        self.assertIn('    bus_write_u16_slow(0x02100FFCu + g_cpu.R[0], (uint16_t)(g_cpu.R[0] * 0x0101u));', body)
        self.assertNotIn('ivalice_bus_write16(', body)
        # The rewrite itself: one store only, comments untouched.
        counts = {}
        self.assertEqual(tool.tight4_rewrite(['    /* bus_write_u32_slow(a, v) */', '    bus_write_u8_slow(a, v);'], counts),
                         ['    /* bus_write_u32_slow(a, v) */', '    ivalice_bus_write8(a, v);'])
        self.assertEqual(tool.tight4_rewrite(['    bus_write_u32_slow(a, v); bus_write_u32_slow(b, w);'], counts),
                         ['    bus_write_u32_slow(a, v); bus_write_u32_slow(b, w);'])
        self.assertEqual(counts, {'bus_write_u8_slow': 1, 'kept': 2})
        # tight2 shards of the same bank equal the tight4 text with the calls restored.
        other = self.tmp / 'startup-tight2'
        tool.main(['--package', str(self.src), '--out', str(other), '--counts', str(self.counts), '--coverage', '1.0', '--tight2'])
        t2 = (other / 'regions_cpu0_00.c').read_text()
        t2 = t2[t2.index('void regions_cpu0_0(void)'):]
        for new, old in (('ivalice_bus_write32(', 'bus_write_u32_slow('), ('ivalice_bus_write8(', 'bus_write_u8_slow(')):
            body = body.replace(new, old)
        self.assertEqual(body, t2)

    def test_tight4_execution_matches(self):
        if find_compiler() is None:
            self.skipTest('no C compiler')
        write_bank(self.src, PROGRAM4)
        self.derive('--tight4')
        out = self.compile_run(TIGHT2_STUB, TIGHT4_HARNESS)
        if os.environ.get('SHOW_LEAN_RUN'):
            print(out)
        self.assertNotIn('mismatch', out)
        self.assertNotIn('unimplemented', out)
        per, plain, tight4, inline_off, per_dma, tight4_dma = out.split('\n')[:6]
        state = lambda line: line.split('steps=')[1].split(' fast=')[0]
        stops = lambda line: line.split(' fast=')[0][4:]
        stores = lambda line: int(line.split(' stores=')[1])
        hits = lambda line: int(line.split(' watch_hits=')[1].split()[0])
        self.assertTrue(per.startswith('0 0 entries=0 steps='), per)
        # Same trace, counters, ring, clock, registers, memory, last_bus_*, slice store count,
        # generation table, watch hits and write counts.
        self.assertEqual(state(per), state(plain))
        self.assertEqual(state(plain), state(tight4))
        self.assertEqual(state(tight4), state(inline_off))
        self.assertEqual(state(per_dma), state(tight4_dma))
        self.assertEqual(stops(plain), stops(tight4))
        self.assertEqual(stops(tight4), stops(inline_off))
        self.assertGreater(stores(tight4), 5)          # inline stores were used
        self.assertEqual(stores(plain), stores(tight4))
        self.assertEqual(stores(inline_off), 0)
        self.assertEqual(stores(tight4_dma), 0)
        self.assertGreaterEqual(hits(per), 2)          # watched code bytes were written (one hit requested an exit)
        self.assertNotIn('full=0/', per)               # page-crossing and MMIO stores took the full path
        # The same model with tight2 shards (every store a call) ends in the same state.
        other = self.tmp / 'startup-tight2'
        tool.main(['--package', str(self.src), '--out', str(other), '--counts', str(self.counts), '--coverage', '1.0', '--tight2'])
        saved, self.out = self.out, other
        t2 = self.compile_run(TIGHT2_STUB, TIGHT4_HARNESS, name='tight2').split('\n')
        self.out = saved
        self.assertEqual(state(t2[2]), state(tight4))
        self.assertEqual(stores(t2[2]), 0)
        # Mutations of the inline store are caught.
        bound = '(a & 0xfffu) + n <= 0x1000u) {\n        uint8_t* const page = ivalice_bus_fast_table[g_nds_active][1]'
        mutations = {
            'page bound': lambda s: s.replace(bound, bound.replace('0x1000u', '0x1003u')),
            'watch check': lambda s: s.replace('if (S->watch_on) {', 'if (0) {'),
            'slice count': lambda s: s.replace('if (S->slice_live) ++S->slice_writes;', ''),
            'store count': lambda s: s.replace('    ++S->writes;\n', '\n'),
            'generation': lambda s: s.replace('++S->gen[g0];', ''),
        }
        for i, (what, edit) in enumerate(mutations.items()):
            bad = self.compile_run(TIGHT2_STUB, TIGHT4_HARNESS, shard_edit=edit, name='mutant%d' % i).split('\n')
            self.assertTrue(state(bad[2]) != state(per) or state(bad[5]) != state(per_dma), what)

    def test_tight_code(self):
        receipt = self.derive('--tight')
        self.assertEqual(receipt['codegen'], 'tight')
        self.assertEqual(receipt['cpus']['0']['lean'], {'lean_boundaries': 8, 'full_boundaries': 1})
        # Every prologue has the translator's shape; every inline boundary follows a tick.
        self.assertEqual(receipt['cpus']['0']['tight'], {'tight_prologues': 8, 'lean_prologues': 0, 'tight_boundaries': 8})
        code = (self.out / 'regions_cpu0_00.c').read_text()
        self.assertIn('#define IVALICE_REGION_TIGHT_CODE 1', code)
        body = code[code.index('void regions_cpu0_0(void)'):]
        self.assertNotIn('ivalice_lean_pre();', body)
        self.assertNotIn('ivalice_lean_continue()', body)
        self.assertIn('    if (!ivalice_tight_pre(0x02000000u, 0u)) { if (runtime_should_yield()) return; '
                      '++g_insn_count[g_nds_active]; if (g_insn_hook_armed) runtime_insn_slow(); }', body)
        # The code-fetch local moves into the prologue, before the _cyc local.
        self.assertIn('    uint32_t _code_02000008;\n'
                      '    if (ivalice_tight_pre(0x02000008u, 0u)) _code_02000008 = ivalice_tight_code(0x02000008u, '
                      'NDS_ARM9_CODE_K(0x02000008u, 0));\n'
                      '    else { if (runtime_should_yield()) return; ++g_insn_count[g_nds_active]; if (g_insn_hook_armed) '
                      'runtime_insn_slow(); _code_02000008 = nds_code_numc(0x02000008u, NDS_ARM9_CODE_K(0x02000008u, 0)); }\n'
                      '    uint32_t _cyc_02000008 = 1u;\n    g_cpu.R[1] += g_cpu.R[0];', body)
        self.assertEqual(body.count('nds_code_numc('), 1)
        # Fused tick + continue, the original pair on the slow branch, then the jump.
        self.assertIn('        { const uint32_t _tick = 1u; if (!ivalice_tight_continue(_tick)) { runtime_tick(_tick); '
                      'if (runtime_unwinding() && !ivalice_block_continue()) return; } }\n        goto L_02000004;', body)
        # bx lr keeps the full boundary (and the tick before it).
        bx = body[body.index('L_02000014: {'):]
        self.assertIn('    runtime_tick(1u);\n    if (runtime_unwinding() && !ivalice_block_continue()) return;\n    goto D_0;',
                      bx[:bx.index('\n    }')])
        # A prologue of another shape keeps the lean form.
        self.assertIsNone(tool.tight_prologue(['    g_cpu.R[15] = 0x02000000u;', '    ++g_insn_count[g_nds_active];'], BASE, 0))

    def test_tight_execution_matches(self):
        if find_compiler() is None:
            self.skipTest('no C compiler')
        self.derive('--tight')
        out = self.compile_run(TIGHT_STUB, TIGHT_HARNESS)
        if os.environ.get('SHOW_LEAN_RUN'):
            print(out)
        self.assertNotIn('mismatch', out)
        self.assertNotIn('unimplemented', out)
        per, plain, tight = out.split('\n')[:3]
        self.assertTrue(per.startswith('0 0 entries=0 steps='), per)
        state = lambda line: line.split('steps=')[1].split(' fast=')[0]
        # Same counters, samples, clock, registers, code-fetch values, ring and tick trace.
        self.assertEqual(state(per), state(plain))
        self.assertEqual(state(plain), state(tight))
        self.assertIn('r5=', per)
        self.assertNotIn('r5=0 ', per)
        self.assertNotIn('samples=0 ', per)
        # Fast paths on and off stop at the same boundaries, and the fast paths were used.
        self.assertEqual(plain.split(' fast=')[0][4:], tight.split(' fast=')[0][4:])
        self.assertEqual(plain.split(' fast=')[1], '0')
        self.assertGreater(int(tight.split(' fast=')[1]), 10)

    def test_lean_execution_matches(self):
        command = find_compiler()
        if command is None:
            self.skipTest('no C compiler')
        self.derive('--lean')
        work = self.tmp / 'run'
        work.mkdir()
        (work / 'runtime_arm.h').write_text(LEAN_STUB)
        shutil.copy(tool.LEAN_HEADER, work / 'dev_region_lean.h')
        funcs, cases = [], []
        for bank, off, *_ in PROGRAM:
            funcs.append('void %s_dev_%x_arm(void);' % (bank, BASE + off))
            cases.append('case 0x%08Xu: return %s_dev_%x_arm;' % (BASE + off, bank, BASE + off))
        funcs += ['void regions_cpu0_0(void);', 'void regions_cpu0_1(void);']
        region_of = '(g_cpu.R[15] < 0x02000040u ? regions_cpu0_0 : regions_cpu0_1)'
        (work / 'harness.c').write_text(LEAN_HARNESS.replace('FUNCS', '\n'.join(funcs)).replace('CASES', ' '.join(cases))
                                        .replace('REGION_OF', region_of))
        sources = [str(work / 'harness.c'), str(self.out / 'regions_cpu0_00.c'),
                   str(self.src / 'authored_cpu0.c'), str(self.src / 'copy_cpu0_7.c')]
        exe = str(work / 'harness.exe')
        if command[0] == 'cl':
            build = command[:-1] + ['/I', str(work), '/Fe' + exe, '/Fo' + str(work) + '\\'] + sources
        else:
            build = command + [exe, '-I', str(work)] + sources
        subprocess.run(build, check=True, capture_output=True, cwd=str(work))
        out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout
        if os.environ.get('SHOW_LEAN_RUN'):
            print(out)
        self.assertNotIn('mismatch', out)
        self.assertNotIn('unimplemented', out)
        per, plain, lean = out.split('\n')[:3]
        self.assertTrue(per.startswith('0 0 entries=0 steps='), per)
        # Same retired trace, clock, registers and ring in all three runs.
        strip = lambda line: line.split(' trace')[1].split(' fast=')[0]
        self.assertEqual(strip(per), strip(plain))
        self.assertEqual(strip(plain), strip(lean))
        self.assertEqual(per.split('steps=')[1].split(' ring=')[0], lean.split('steps=')[1].split(' ring=')[0])
        # Lean on and off stop at the same boundaries (same entries), and lean really used the fast path.
        self.assertEqual(plain.split(' trace')[0][4:], lean.split(' trace')[0][4:])
        self.assertEqual(plain.split(' fast=')[1], '0')
        self.assertGreater(int(lean.split(' fast=')[1]), 10)


if __name__ == '__main__':
    unittest.main()
