"""Authored (invented) payloads for the differential-test harness.

Each entry is a small function written for this project to exercise one
translator area: loops, memory forms, stack frames, stubbed calls, tail exits,
flags, multiplies, SWI, PSR transfer, Thumb, interworking and jump tables, plus
seeded random straight-line blocks. Nothing here comes from game code.
"""
import random
import struct

from armasm import (BX_LR, T_BX_LR, Program, block, blx_reg, branch, bx, clz, dp, mem, memh, mrs, msr_flags_imm,
                    msr_reg, mul, mull, pop, push, qop, random_arm_block, random_thumb_block, smul, swi, t_addsub,
                    t_alu, t_b, t_bcond, t_bl_pair, t_hi, t_imm, t_mem_imm, t_mem_reg, t_pop, t_push, t_shift)

BASE = 0x02010000
EXTERNAL = 0x02030000   # call/jump targets deliberately outside every payload


def L(name, fn):
    return lambda at, labels: fn(at, labels[name])


def arm_functions():
    out = []

    def add(name, build):
        out.append((name, False, build))

    def sum_loop(p):
        p.emit(dp('and', 1, 1, imm=63), dp('mov', 2, 0, imm=0))
        p.label('loop')
        p.emit(dp('cmp', 0, 1, imm=0), L('done', lambda at, t: branch(at, t, cond='eq')),
               mem(True, 3, 0, 4, pre=False), dp('add', 2, 2, rm=3), dp('sub', 1, 1, imm=1, s=True),
               L('loop', lambda at, t: branch(at, t, cond='ne')))
        p.label('done')
        p.emit(dp('mov', 0, 0, rm=2), BX_LR)
    add('sum_words_loop', sum_loop)

    def copy_bytes(p):
        p.emit(dp('and', 2, 2, imm=0x3f))
        p.label('loop')
        p.emit(dp('sub', 2, 2, imm=1, s=True), mem(True, 3, 1, 1, byte=True, pre=False, cond='pl'),
               mem(False, 3, 0, 1, byte=True, pre=False, cond='pl'), L('loop', lambda at, t: branch(at, t, cond='gt')),
               BX_LR)
    add('copy_bytes_conditional', copy_bytes)

    def stack_frame(p):
        p.emit(push([4, 5, 6, 7, 14]), dp('sub', 13, 13, imm=16), mem(False, 0, 13, 0), mem(False, 1, 13, 4),
               memh('strh', 2, 13, 8), memh('ldrsh', 4, 13, 8), mem(True, 5, 13, 4), mem(True, 6, 13, 0),
               dp('add', 0, 4, rm=5, shift='lsl', amt=3), dp('eor', 0, 0, rm=6, shift='ror', amt=7),
               dp('add', 13, 13, imm=16), pop([4, 5, 6, 7, 15]))
    add('stack_frame_roundtrip', stack_frame)

    def calls(p):
        p.emit(push([4, 14]), dp('mov', 4, 0, rm=0),
               lambda at, t: branch(at, EXTERNAL, link=True), dp('add', 0, 0, rm=4),
               lambda at, t: branch(at, EXTERNAL + 0x40, link=True, cond='ne'), dp('mov', 1, 0, imm=5),
               pop([4, 15]))
    add('direct_calls_stubbed', calls)

    def blx_call(p):
        p.emit(push([14]), L('pool', lambda at, t: mem(True, 12, 15, t - at - 8)), blx_reg(12),
               dp('add', 0, 0, imm=1), pop([15]))
        p.label('end')
    add('blx_register_call', blx_call)

    def tail(p):
        p.emit(dp('cmp', 0, 0, imm=0), lambda at, t: branch(at, EXTERNAL + 0x80, cond='ne'),
               dp('mov', 0, 0, imm=1), BX_LR)
    add('tail_jump_exit', tail)

    def flags(p):
        p.emit(dp('add', 2, 0, rm=1, s=True), dp('adc', 3, 0, rm=1, s=True), dp('sbc', 4, 1, rm=0, s=True),
               dp('rsc', 5, 0, imm=0x10, s=True), dp('mov', 6, 0, imm=1, cond='vs'), dp('mov', 6, 0, imm=2, cond='hi'),
               dp('teq', 0, 2, rm=3), dp('mvn', 7, 0, rm=4, cond='mi'), dp('tst', 0, 5, imm=0xff000000),
               dp('orr', 0, 2, rm=6, cond='ge'), dp('bic', 0, 0, rm=7, shift='asr', rs=1, s=True),
               dp('cmn', 0, 0, rm=1), dp('mov', 1, 0, rm=0, shift='ror', amt=0, s=True), BX_LR)
    add('flags_and_conditions', flags)

    def muls(p):
        p.emit(mul(4, 0, 1, s=True), mul(5, 1, 2, rn=4), mull('umull', 6, 7, 0, 1), mull('smlal', 6, 7, 2, 3, s=True),
               mull('smull', 8, 9, 3, 0), clz(10, 1), qop('qadd', 11, 0, 1), qop('qdsub', 12, 2, 3),
               smul('smla', 0, 1, 2, 3, 1, 0), smul('smlaw', 1, 2, 3, 0, 0, 1), smul('smulw', 2, 3, 0, 0, 0, 0),
               smul('smul', 3, 0, 1, 0, 1, 1), smul('smlal', 5, 1, 2, 4, 0, 1), BX_LR)
    add('multiply_dsp_clz', muls)

    def swis(p):
        p.emit(push([14]), swi(0x090000), dp('add', 0, 0, rm=1), swi(0x0d0000), pop([15]))
    add('swi_stubbed', swis)

    def psr(p):
        p.emit(mrs(1), dp('orr', 2, 1, imm=0x80), msr_reg(1, 2), mrs(3), msr_reg(1, 1), msr_flags_imm(0x60000000),
               mrs(0), BX_LR)
    add('mrs_msr_cpsr', psr)

    def halves(p):
        p.emit(dp('bic', 0, 0, imm=7), memh('ldrsh', 2, 0, 2), memh('ldrsb', 3, 0, 5), memh('ldrh', 4, 0, 6),
               memh('strh', 2, 0, 0x10), memh('ldrd', 6, 0, 8), memh('strd', 6, 0, 0x18, pre=True, wb=True),
               memh('ldrsh', 5, 0, rm=1), memh('ldrh', 1, 0, -4, pre=False), dp('add', 0, 2, rm=3), BX_LR)
    add('halfword_signed_doubleword', halves)

    def blocks(p):
        p.emit(dp('bic', 0, 0, imm=3), block(False, 0, [1, 2, 3], 'ia', True), block(False, 0, [4, 5], 'db', True),
               block(True, 0, [6, 7, 8], 'ib'), block(True, 0, [9, 10], 'da', True), push([0, 1, 14]),
               pop([2, 3, 14]), dp('add', 0, 6, rm=9), BX_LR)
    add('ldm_stm_modes', blocks)

    def jump_table(p):
        p.emit(dp('and', 0, 0, imm=3), mem(True, 15, 15, rm=0, shift='lsl', amt=2), dp('mov', 0, 0, imm=0))
        for k in range(4):
            p.emit(L('case%d' % k, lambda at, t: t))
        for k in range(4):
            p.label('case%d' % k)
            p.emit(dp('add', 0, 1, imm=k * 3), BX_LR)
    add('jump_table_ldr_pc', jump_table)

    def shifts(p):
        p.emit(dp('mov', 2, 0, rm=0, shift='lsl', rs=1, s=True), dp('mov', 3, 0, rm=0, shift='lsr', rs=1, s=True),
               dp('mov', 4, 0, rm=0, shift='asr', rs=1, s=True), dp('mov', 5, 0, rm=0, shift='ror', rs=1, s=True),
               dp('mov', 6, 0, rm=0, shift='lsr', amt=0, s=True), dp('mov', 7, 0, rm=0, shift='asr', amt=0, s=True),
               dp('add', 0, 2, rm=3), dp('eor', 0, 0, rm=4), dp('sub', 0, 0, rm=5), BX_LR)
    add('register_and_edge_shifts', shifts)

    def blx_imm(p):
        p.emit(push([14]), lambda at, t: 0xFA000000 | (((EXTERNAL + 0x100 - at - 8) >> 2) & 0xffffff),
               dp('add', 0, 0, imm=2), pop([15]))
    add('blx_immediate_to_thumb', blx_imm)

    def swap(p):
        p.emit(dp('bic', 0, 0, imm=3), 0xE1003091, 0xE1404092,
               dp('add', 0, 3, rm=4), BX_LR)
    add('swp_swpb', swap)

    def io_poll(p):
        p.emit(L('pool', lambda at, t: mem(True, 1, 15, t - at - 8)), dp('mov', 2, 0, imm=0))
        p.label('loop')
        p.emit(mem(True, 3, 1, 0), dp('add', 2, 2, imm=1), dp('tst', 0, 3, imm=0x80000000),
               L('loop', lambda at, t: branch(at, t, cond='ne')), dp('mov', 0, 0, rm=2), BX_LR)
        p.label('end')
    add('io_status_poll', io_poll)
    return out


def thumb_functions():
    out = []

    def add(name, build):
        out.append((name, True, build))

    def loop(p):
        p.emit(t_imm('mov', 2, 0), t_imm('mov', 3, 31), t_alu('and', 1, 3))
        p.label('loop')
        p.emit(t_imm('cmp', 1, 0), t_bcond('eq', 'done'), t_mem_imm('ldrh', 3, 0, 0), t_addsub(False, 0, 0, imm=2),
               t_addsub(False, 2, 2, rn=3), t_addsub(True, 1, 1, imm=1), t_b('loop'))
        p.label('done')
        p.emit(t_addsub(False, 0, 2, imm=0), T_BX_LR)
    add('thumb_halfword_sum', loop)

    def calls(p):
        pre, suf = t_bl_pair(EXTERNAL + 0x200)
        pre2, suf2 = t_bl_pair(EXTERNAL + 0x300)
        p.emit(t_push([4], lr=True), t_addsub(False, 4, 1, imm=0), pre, suf, t_addsub(False, 0, 0, rn=4), pre2, suf2,
               t_alu('mul', 0, 4), t_pop([4], pc=True))
    add('thumb_bl_calls', calls)

    def alu(p):
        p.emit(t_alu('adc', 0, 1), t_alu('sbc', 2, 3), t_alu('ror', 4, 1), t_alu('neg', 5, 0), t_alu('mvn', 6, 2),
               t_alu('lsl', 1, 3), t_alu('asr', 2, 3), t_shift('lsr', 3, 0, 0), t_shift('asr', 7, 6, 31),
               t_alu('bic', 0, 7), t_alu('cmn', 0, 5), t_alu('orr', 0, 4), t_hi('add', 8, 0), t_hi('cmp', 8, 1),
               t_hi('mov', 0, 8), T_BX_LR)
    add('thumb_alu_flags', alu)

    def mems(p):
        p.emit(t_imm('mov', 3, 0xfc), t_alu('and', 0, 3), t_mem_reg('ldrsb', 1, 0, 3), t_mem_reg('ldrsh', 2, 0, 3),
               t_mem_reg('strh', 1, 0, 3), t_mem_imm('strb', 2, 0, 7), t_mem_imm('ldr', 4, 0, 4),
               0x9000 | (1 << 8) | 1, 0x9800 | (5 << 8) | 1, 0xA800 | (6 << 8) | 2, 0xA000 | (7 << 8) | 1,
               0xB082, 0xB002, 0xC000 | (0 << 8) | 0x0e, 0xC800 | (0 << 8) | 0x06, t_addsub(False, 0, 4, rn=5),
               T_BX_LR)
    add('thumb_memory_forms', mems)

    def bx_exit(p):
        p.emit(t_imm('cmp', 0, 3), t_bcond('hi', 'out'), t_imm('mov', 0, 7), T_BX_LR)
        p.label('out')
        p.emit(t_hi('mov', 12, 1), 0x4700 | (12 << 3))
    add('thumb_bx_register_exit', bx_exit)

    def poppc_arm(p):
        p.emit(t_push([0, 1], lr=True), t_pop([2, 3], pc=True))
    add('thumb_pop_pc_interwork', poppc_arm)
    return out


def build_suite(random_blocks=24, block_length=20, seed=20261123):
    """Returns (image bytes, base, [(start, end, thumb, name)])."""
    blobs = []
    address = BASE
    functions = []
    rng = random.Random(seed)
    specs = arm_functions() + thumb_functions()
    for k in range(random_blocks):
        words = random_arm_block(rng, block_length)
        specs.append(('random_arm_%02d' % k, False, (lambda w: lambda p: p.emit(*(w + [BX_LR])))(words)))
    for k in range(random_blocks):
        half = random_thumb_block(rng, block_length)
        specs.append(('random_thumb_%02d' % k, True, (lambda w: lambda p: p.emit(*(w + [T_BX_LR])))(half)))
    for name, thumb, build in specs:
        p = Program(address, thumb)
        build(p)
        code_size = p.size()
        # A literal pool, when used, follows the code and lies outside the function range.
        p.labels.setdefault('pool', address + code_size + (2 if thumb and code_size % 4 else 0))
        code = p.assemble()
        if thumb and len(code) % 4:
            code += b'\x00\x00'
        pool = struct.pack('<I', EXTERNAL + 0x400 if name != 'io_status_poll' else 0x04000100)
        blob = code + pool if 'pool' in p.labels and name in ('blx_register_call', 'io_status_poll') else code
        functions.append((address, address + code_size, thumb, name))
        blobs.append((address, blob))
        address += (len(blob) + 31) & ~15
    image = bytearray(address - BASE)
    for at, blob in blobs:
        image[at - BASE:at - BASE + len(blob)] = blob
    return bytes(image), BASE, functions
