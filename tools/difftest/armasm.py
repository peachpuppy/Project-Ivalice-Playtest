"""Tiny ARM/Thumb encoder for authored (invented) differential-test payloads.

Only the forms the synthetic suite needs. Every payload here is written by the
project; none is derived from game code.
"""
import random
import struct

COND = {'eq': 0, 'ne': 1, 'cs': 2, 'cc': 3, 'mi': 4, 'pl': 5, 'vs': 6, 'vc': 7,
        'hi': 8, 'ls': 9, 'ge': 10, 'lt': 11, 'gt': 12, 'le': 13, 'al': 14}
DP = {'and': 0, 'eor': 1, 'sub': 2, 'rsb': 3, 'add': 4, 'adc': 5, 'sbc': 6, 'rsc': 7,
      'tst': 8, 'teq': 9, 'cmp': 10, 'cmn': 11, 'orr': 12, 'mov': 13, 'bic': 14, 'mvn': 15}
SHIFT = {'lsl': 0, 'lsr': 1, 'asr': 2, 'ror': 3}
BX_LR = 0xE12FFF1E


def encode_imm(value):
    value &= 0xffffffff
    for rot in range(16):
        v = ((value << (2 * rot)) | (value >> (32 - 2 * rot))) & 0xffffffff if rot else value
        if v < 256:
            return (rot << 8) | v
    raise ValueError('immediate not encodable: 0x%x' % value)


def dp(op, rd=0, rn=0, imm=None, rm=None, shift='lsl', amt=0, rs=None, s=False, cond='al'):
    word = (COND[cond] << 28) | (DP[op] << 21) | (int(s or DP[op] in (8, 9, 10, 11)) << 20) | (rn << 16) | (rd << 12)
    if imm is not None:
        return word | (1 << 25) | encode_imm(imm)
    if rs is not None:
        return word | (rs << 8) | (SHIFT[shift] << 5) | (1 << 4) | rm
    return word | ((amt & 31) << 7) | (SHIFT[shift] << 5) | rm


def mem(load, rd, rn, off=0, byte=False, pre=True, wb=False, rm=None, shift='lsl', amt=0, cond='al'):
    up = 1
    if rm is None and off < 0:
        up, off = 0, -off
    word = (COND[cond] << 28) | (1 << 26) | (int(pre) << 24) | (up << 23) | (int(byte) << 22)
    word |= (int(wb) << 21) | (int(load) << 20) | (rn << 16) | (rd << 12)
    if rm is not None:
        return word | (1 << 25) | ((amt & 31) << 7) | (SHIFT[shift] << 5) | rm
    return word | off


def memh(kind, rd, rn, off=0, pre=True, wb=False, rm=None, cond='al'):
    """kind: strh, ldrh, ldrsb, ldrsh, ldrd, strd."""
    load, sh = {'strh': (0, 1), 'ldrh': (1, 1), 'ldrsb': (1, 2), 'ldrsh': (1, 3),
                'ldrd': (0, 2), 'strd': (0, 3)}[kind]
    up = 1
    if rm is None and off < 0:
        up, off = 0, -off
    word = (COND[cond] << 28) | (int(pre) << 24) | (up << 23) | (int(wb) << 21) | (load << 20)
    word |= (rn << 16) | (rd << 12) | (1 << 7) | (sh << 5) | (1 << 4)
    if rm is None:
        return word | (1 << 22) | ((off >> 4) << 8) | (off & 15)
    return word | rm


def block(load, rn, regs, mode='ia', wb=False, cond='al'):
    p, u = {'ia': (0, 1), 'ib': (1, 1), 'da': (0, 0), 'db': (1, 0)}[mode]
    mask = 0
    for r in regs:
        mask |= 1 << r
    return (COND[cond] << 28) | (4 << 25) | (p << 24) | (u << 23) | (int(wb) << 21) | (int(load) << 20) | (rn << 16) | mask


def push(regs):
    return block(False, 13, regs, 'db', True)


def pop(regs):
    return block(True, 13, regs, 'ia', True)


def mul(rd, rm, rs, rn=None, s=False, cond='al'):
    word = (COND[cond] << 28) | (int(s) << 20) | (rd << 16) | (rs << 8) | 0x90 | rm
    if rn is not None:
        word |= (1 << 21) | (rn << 12)
    return word


def mull(kind, lo, hi, rm, rs, s=False, cond='al'):
    op = {'umull': 4, 'umlal': 5, 'smull': 6, 'smlal': 7}[kind]
    return (COND[cond] << 28) | (op << 21) | (int(s) << 20) | (hi << 16) | (lo << 12) | (rs << 8) | 0x90 | rm


def clz(rd, rm):
    return 0xE16F0F10 | (rd << 12) | rm


def qop(kind, rd, rm, rn):
    op = {'qadd': 0, 'qsub': 1, 'qdadd': 2, 'qdsub': 3}[kind]
    return 0xE1000050 | (op << 21) | (rn << 16) | (rd << 12) | rm


def smul(kind, rd, rm, rs, rn=0, x=0, y=0):
    """smla/smlaw/smulw/smlal/smul with x (Rm top) and y (Rs top) selectors."""
    op, xbit = {'smla': (0, x), 'smlaw': (1, 0), 'smulw': (1, 1), 'smlal': (2, x), 'smul': (3, x)}[kind]
    return 0xE1000080 | (op << 21) | (rd << 16) | (rn << 12) | (rs << 8) | (y << 6) | (xbit << 5) | rm


def mrs(rd):
    return 0xE10F0000 | (rd << 12)


def msr_flags_imm(value):
    return 0xE328F000 | encode_imm(value)


def msr_reg(mask, rm):
    return 0xE120F000 | (mask << 16) | rm


def swi(n):
    return 0xEF000000 | n


def branch(at, target, link=False, cond='al'):
    off = ((target - at - 8) >> 2) & 0xffffff
    return (COND[cond] << 28) | (5 << 25) | (int(link) << 24) | off


def blx_reg(rm):
    return 0xE12FFF30 | rm


def bx(rm):
    return 0xE12FFF10 | rm


class Program:
    """Two-pass assembler: items are words or callables(address, labels) -> word."""

    def __init__(self, base, thumb=False):
        self.base = base
        self.thumb = thumb
        self.items = []
        self.labels = {}

    def label(self, name):
        self.labels[name] = self.base + self.size()

    def size(self):
        return sum(2 if self.thumb else 4 for _ in self.items)

    def emit(self, *items):
        self.items.extend(items)

    def assemble(self):
        out = []
        width = 2 if self.thumb else 4
        for index, item in enumerate(self.items):
            at = self.base + index * width
            word = item(at, self.labels) if callable(item) else item
            out.append(word)
        return struct.pack('<%d%s' % (len(out), 'H' if self.thumb else 'I'), *out)


# ---- Thumb ------------------------------------------------------------------

def t_imm(op, rd, imm):
    return {'mov': 0x2000, 'cmp': 0x2800, 'add': 0x3000, 'sub': 0x3800}[op] | (rd << 8) | imm


def t_alu(op, rd, rs):
    ops = ['and', 'eor', 'lsl', 'lsr', 'asr', 'adc', 'sbc', 'ror', 'tst', 'neg', 'cmp', 'cmn', 'orr', 'mul', 'bic', 'mvn']
    return 0x4000 | (ops.index(op) << 6) | (rs << 3) | rd


def t_shift(op, rd, rs, amt):
    return ({'lsl': 0, 'lsr': 1, 'asr': 2}[op] << 11) | (amt << 6) | (rs << 3) | rd


def t_addsub(sub, rd, rs, rn=None, imm=None):
    word = 0x1800 | (int(sub) << 9) | (rs << 3) | rd
    return word | (0x400 | (imm << 6) if imm is not None else rn << 6)


def t_mem_imm(kind, rd, rb, off):
    base = {'str': (0x6000, 4), 'ldr': (0x6800, 4), 'strb': (0x7000, 1), 'ldrb': (0x7800, 1),
            'strh': (0x8000, 2), 'ldrh': (0x8800, 2)}[kind]
    return base[0] | ((off // base[1]) << 6) | (rb << 3) | rd


def t_mem_reg(kind, rd, rb, ro):
    op = ['str', 'strh', 'strb', 'ldrsb', 'ldr', 'ldrh', 'ldrb', 'ldrsh'].index(kind)
    return 0x5000 | (op << 9) | (ro << 6) | (rb << 3) | rd


def t_push(regs, lr=False):
    return 0xB400 | (int(lr) << 8) | sum(1 << r for r in regs)


def t_pop(regs, pc=False):
    return 0xBC00 | (int(pc) << 8) | sum(1 << r for r in regs)


def t_bcond(cond, target_label):
    def f(at, labels):
        off = (labels[target_label] - at - 4) >> 1
        return 0xD000 | (COND[cond] << 8) | (off & 0xff)
    return f


def t_b(target_label):
    def f(at, labels):
        return 0xE000 | (((labels[target_label] - at - 4) >> 1) & 0x7ff)
    return f


def t_bl_pair(target):
    """Returns two callables (prefix, suffix) for BL to an absolute target."""
    def pre(at, labels):
        off = target - (at + 4)
        return 0xF000 | ((off >> 12) & 0x7ff)
    def suf(at, labels):
        off = target - (at + 2)
        return 0xF800 | ((off >> 1) & 0x7ff)
    return pre, suf


T_BX_LR = 0x4770


def t_hi(op, rd, rm):
    o = {'add': 0, 'cmp': 1, 'mov': 2}[op]
    return 0x4400 | (o << 8) | ((rd >> 3) << 7) | ((rm >> 3) << 6) | ((rm & 7) << 3) | (rd & 7)


# ---- random straight-line blocks -------------------------------------------

SAFE = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12]   # never r13/r14/r15 as destinations


def random_arm_block(rng, length):
    """Random straight-line ARM instructions that never write PC/LR/SP."""
    words = []
    while len(words) < length:
        kind = rng.randrange(9)
        cond = rng.choice(list(COND)) if rng.random() < 0.3 else 'al'
        rd, rn, rm, rs = (rng.choice(SAFE) for _ in range(4))
        if kind <= 2:
            op = rng.choice(list(DP))
            s = rng.random() < 0.5
            if op in ('mov', 'mvn'):
                rn = 0
            if op in ('tst', 'teq', 'cmp', 'cmn'):
                rd = 0
            form = rng.randrange(3)
            if form == 0:
                imm = rng.randrange(256)
                rot = rng.randrange(16)
                value = ((imm >> (2 * rot)) | (imm << (32 - 2 * rot))) & 0xffffffff if rot else imm
                words.append(dp(op, rd, rn, imm=value, s=s, cond=cond))
            elif form == 1:
                words.append(dp(op, rd, rn, rm=rm, shift=rng.choice(list(SHIFT)), amt=rng.randrange(32), s=s, cond=cond))
            else:
                words.append(dp(op, rd, rn, rm=rm, shift=rng.choice(list(SHIFT)), rs=rs, s=s, cond=cond))
        elif kind == 3:
            if rng.random() < 0.5:
                if rd == rm:
                    continue
                words.append(mul(rd, rm, rs, rn if rng.random() < 0.5 else None, s=rng.random() < 0.5, cond=cond))
            else:
                lo, hi = rng.sample(SAFE, 2)
                words.append(mull(rng.choice(['umull', 'umlal', 'smull', 'smlal']), lo, hi, rm, rs,
                                  s=rng.random() < 0.5, cond=cond))
        elif kind == 4:
            choice = rng.randrange(4)
            if choice == 0:
                words.append(clz(rd, rm))
            elif choice == 1:
                words.append(qop(rng.choice(['qadd', 'qsub', 'qdadd', 'qdsub']), rd, rm, rn))
            elif choice == 2:
                k = rng.choice(['smla', 'smlaw', 'smulw', 'smul'])
                words.append(smul(k, rd, rm, rs, rn, rng.randrange(2), rng.randrange(2)))
            else:
                lo, hi = rng.sample(SAFE, 2)
                words.append(smul('smlal', hi, rm, rs, lo, rng.randrange(2), rng.randrange(2)))
        elif kind in (5, 6):
            load = rng.random() < 0.5
            pre = rng.random() < 0.7
            wb = (not pre) or rng.random() < 0.3
            if load and wb and rn == rd:
                continue
            if rng.random() < 0.5:
                words.append(mem(load, rd, rn, rng.randrange(-4095, 4096), byte=rng.random() < 0.3, pre=pre,
                                 wb=wb and pre, cond=cond))
            else:
                words.append(mem(load, rd, rn, rm=rm, shift=rng.choice(list(SHIFT)), amt=rng.randrange(32),
                                 byte=rng.random() < 0.3, pre=pre, wb=wb and pre, cond=cond))
        elif kind == 7:
            k = rng.choice(['strh', 'ldrh', 'ldrsb', 'ldrsh', 'ldrd', 'strd'])
            pre = rng.random() < 0.7
            wb = (not pre) or rng.random() < 0.3
            if k in ('ldrd', 'strd'):
                rd = rng.choice([0, 2, 4, 6, 8, 10])
                if wb and rn in (rd, rd + 1):
                    continue
            elif k != 'strh' and wb and rn == rd:
                continue
            if rng.random() < 0.6:
                words.append(memh(k, rd, rn, rng.randrange(-255, 256), pre=pre, wb=wb and pre, cond=cond))
            else:
                if k == 'ldrd' and rm in (rd, rd + 1):
                    continue
                words.append(memh(k, rd, rn, rm=rm, pre=pre, wb=wb and pre, cond=cond))
        else:
            regs = sorted(rng.sample(SAFE, rng.randrange(1, 6)))
            load = rng.random() < 0.5
            wb = rng.random() < 0.5
            if wb and rn in regs and (load or rn != regs[0]):
                continue
            words.append(block(load, rn, regs, rng.choice(['ia', 'ib', 'da', 'db']), wb, cond))
    return words


def random_thumb_block(rng, length):
    """Random Thumb formats 1-4, 7-12, 15 (no branches, no PC/LR writes)."""
    out = []
    lo = list(range(8))
    while len(out) < length:
        k = rng.randrange(10)
        rd, rs, rn = (rng.choice(lo) for _ in range(3))
        if k == 0:
            out.append(t_shift(rng.choice(['lsl', 'lsr', 'asr']), rd, rs, rng.randrange(32)))
        elif k == 1:
            out.append(t_addsub(rng.random() < 0.5, rd, rs, rn=rn) if rng.random() < 0.5
                       else t_addsub(rng.random() < 0.5, rd, rs, imm=rng.randrange(8)))
        elif k == 2:
            out.append(t_imm(rng.choice(['mov', 'cmp', 'add', 'sub']), rd, rng.randrange(256)))
        elif k in (3, 4):
            out.append(0x4000 | (rng.randrange(16) << 6) | (rs << 3) | rd)
        elif k == 5:
            out.append(t_mem_reg(rng.choice(['str', 'strh', 'strb', 'ldrsb', 'ldr', 'ldrh', 'ldrb', 'ldrsh']), rd, rs, rn))
        elif k == 6:
            kind = rng.choice(['str', 'ldr', 'strb', 'ldrb', 'strh', 'ldrh'])
            scale = {'str': 4, 'ldr': 4, 'strb': 1, 'ldrb': 1, 'strh': 2, 'ldrh': 2}[kind]
            out.append(t_mem_imm(kind, rd, rs, rng.randrange(32) * scale))
        elif k == 7:
            out.append((0x9800 if rng.random() < 0.5 else 0x9000) | (rd << 8) | rng.randrange(256))
        elif k == 8:
            out.append((0xA800 if rng.random() < 0.5 else 0xA000) | (rd << 8) | rng.randrange(256))
        else:
            regs = sorted(rng.sample(lo, rng.randrange(1, 5)))
            load = rng.random() < 0.5
            if not load and rd in regs and rd != regs[0]:
                continue
            out.append((0xC800 if load else 0xC000) | (rd << 8) | sum(1 << r for r in regs))
    return out
