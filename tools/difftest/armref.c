/* armref.c - Project-authored ARMv5TE (ARM946E-S) reference interpreter.
 * See armref.h for scope. Semantics follow the ARM Architecture Reference
 * Manual, ARMv5TE edition; where the manual leaves a choice to the
 * implementation, the ARM946E-S choice is used and commented.
 */
#include "armref.h"

#include <string.h>

typedef struct Ctx {
    ArmRefCpu* cpu;
    const ArmRefBus* bus;
    ArmRefStep* info;
    uint32_t pc;     /* address of the current instruction */
    int thumb;
} Ctx;

static uint32_t ror32(uint32_t v, unsigned n) {
    n &= 31u;
    return n ? (v >> n) | (v << (32u - n)) : v;
}
static uint32_t cflag(const Ctx* c) { return (c->cpu->cpsr >> 29) & 1u; }

static int cond_pass(uint32_t cpsr, unsigned cond) {
    const int n = (cpsr >> 31) & 1, z = (cpsr >> 30) & 1, cy = (cpsr >> 29) & 1, v = (cpsr >> 28) & 1;
    switch (cond & 15u) {
    case 0: return z;            case 1: return !z;
    case 2: return cy;           case 3: return !cy;
    case 4: return n;            case 5: return !n;
    case 6: return v;            case 7: return !v;
    case 8: return cy && !z;     case 9: return !cy || z;
    case 10: return n == v;      case 11: return n != v;
    case 12: return !z && n == v; case 13: return z || n != v;
    case 14: return 1;           default: return 0;
    }
}

static void set_nz(Ctx* c, uint32_t r) {
    c->cpu->cpsr = (c->cpu->cpsr & ~(ARMREF_N | ARMREF_Z)) | (r & ARMREF_N) | (r == 0 ? ARMREF_Z : 0u);
}
static void set_c(Ctx* c, uint32_t carry) {
    c->cpu->cpsr = (c->cpu->cpsr & ~ARMREF_C) | (carry ? ARMREF_C : 0u);
}
static void set_v(Ctx* c, uint32_t ov) {
    c->cpu->cpsr = (c->cpu->cpsr & ~ARMREF_V) | (ov ? ARMREF_V : 0u);
}
static void set_q(Ctx* c) { c->cpu->cpsr |= ARMREF_Q; }

/* a + b + carry_in with full NZCV. */
static uint32_t add_flags(Ctx* c, uint32_t a, uint32_t b, uint32_t cin, int s) {
    const uint64_t wide = (uint64_t)a + b + cin;
    const uint32_t r = (uint32_t)wide;
    if (s) {
        set_nz(c, r);
        set_c(c, (uint32_t)(wide >> 32));
        set_v(c, (~(a ^ b) & (a ^ r)) >> 31);
    }
    return r;
}
/* a - b - (1 - carry_in); C is NOT borrow. */
static uint32_t sub_flags(Ctx* c, uint32_t a, uint32_t b, uint32_t cin, int s) {
    return add_flags(c, a, ~b, cin, s);
}

static int fail(Ctx* c, ArmRefStatus st, const char* why) {
    c->info->status = st;
    c->info->reason = why;
    return (int)st;
}

static uint32_t rd32(Ctx* c, uint32_t a) { return c->bus->read(c->bus->ctx, a & ~3u, 4); }
static uint32_t rd16(Ctx* c, uint32_t a) {
    if (a & 1u) c->info->unaligned = 1; /* ARM946E-S: reads the aligned halfword */
    return c->bus->read(c->bus->ctx, a & ~1u, 2) & 0xffffu;
}
static uint32_t rd8(Ctx* c, uint32_t a) { return c->bus->read(c->bus->ctx, a, 1) & 0xffu; }
static void wr32(Ctx* c, uint32_t a, uint32_t v) { c->bus->write(c->bus->ctx, a & ~3u, v, 4); }
static void wr16(Ctx* c, uint32_t a, uint32_t v) {
    if (a & 1u) c->info->unaligned = 1;
    c->bus->write(c->bus->ctx, a & ~1u, v & 0xffffu, 2);
}
static void wr8(Ctx* c, uint32_t a, uint32_t v) { c->bus->write(c->bus->ctx, a, v & 0xffu, 1); }

/* LDR word: the ARM946E-S loads the aligned word and rotates it so the
 * addressed byte lands in bits 7:0. */
static uint32_t ldr_word(Ctx* c, uint32_t a) { return ror32(rd32(c, a), (a & 3u) * 8u); }

int armref_armv4_halfwords = 0;
int armref_v4t = 0;

static void branch_exchange(Ctx* c, uint32_t target);

/* PC loaded from memory (LDR pc, LDM {..pc}, POP {pc}). ARMv5 interworks on
 * bit 0; ARMv4T (ARM7TDMI) does not: the state is unchanged and the low bits
 * are ignored (an ARM target with bits 1:0 set is reported as UNPREDICTABLE). */
static void load_pc(Ctx* c, uint32_t v) {
    if (!armref_v4t) { branch_exchange(c, v); return; }
    if (c->cpu->cpsr & ARMREF_T) { c->cpu->r[15] = v & ~1u; return; }
    if (v & 3u) { c->info->status = ARMREF_UNPREDICTABLE; c->info->reason = "ARMv4 PC load with low bits set"; }
    c->cpu->r[15] = v & ~3u;
}
static int v5_only(Ctx* c, const char* what) { return fail(c, ARMREF_UNDEFINED, what); }

/* Misaligned LDRH/LDRSH are UNPREDICTABLE in ARMv5. Default: the ARM946E-S
 * reads the aligned halfword (zero- or sign-extended). With
 * armref_armv4_halfwords set, use the ARMv4 (ARM7TDMI) results instead: LDRH
 * rotates the aligned halfword right by 8 within 32 bits, LDRSH loads the
 * signed byte at the odd address. */
static uint32_t ldrh_val(Ctx* c, uint32_t a) {
    const uint32_t h = rd16(c, a);
    if ((a & 1u) && armref_armv4_halfwords) return ror32(h, 8);
    return h;
}
static uint32_t ldrsh_val(Ctx* c, uint32_t a) {
    if ((a & 1u) && armref_armv4_halfwords) {
        c->info->unaligned = 1;
        return (uint32_t)(int32_t)(int8_t)rd8(c, a);
    }
    return (uint32_t)(int32_t)(int16_t)rd16(c, a);
}

/* Register read with the pipeline offset applied for r15. */
static uint32_t reg(const Ctx* c, unsigned n) {
    if (n == 15) return c->pc + (c->thumb ? 4u : 8u);
    return c->cpu->r[n];
}

/* PC write with ARMv5 interworking (LDR/LDM/POP/BX): bit 0 selects Thumb.
 * An ARM target with bit 1 set is UNPREDICTABLE; the caller's state is rolled
 * back by armref_step when that is reported. */
static void branch_exchange(Ctx* c, uint32_t target) {
    if (!(target & 1u) && (target & 2u)) {
        c->info->status = ARMREF_UNPREDICTABLE;
        c->info->reason = "interworking branch to unaligned ARM address";
    }
    if (target & 1u) {
        c->cpu->cpsr |= ARMREF_T;
        c->cpu->r[15] = target & ~1u;
    } else {
        c->cpu->cpsr &= ~ARMREF_T;
        c->cpu->r[15] = target & ~3u;
    }
}

/* ---- Shifter --------------------------------------------------------- */

static uint32_t shift_imm(Ctx* c, uint32_t v, unsigned type, unsigned amt, uint32_t* carry) {
    *carry = cflag(c);
    switch (type) {
    case 0: /* LSL */
        if (amt == 0) return v;
        *carry = (v >> (32u - amt)) & 1u;
        return v << amt;
    case 1: /* LSR #0 encodes LSR #32 */
        if (amt == 0) { *carry = v >> 31; return 0; }
        *carry = (v >> (amt - 1u)) & 1u;
        return v >> amt;
    case 2: /* ASR #0 encodes ASR #32 */
        if (amt == 0) { *carry = v >> 31; return (v & 0x80000000u) ? 0xffffffffu : 0u; }
        *carry = (v >> (amt - 1u)) & 1u;
        return (uint32_t)((int32_t)v >> amt);
    default: /* ROR #0 encodes RRX */
        if (amt == 0) { *carry = v & 1u; return (cflag(c) << 31) | (v >> 1); }
        *carry = (v >> (amt - 1u)) & 1u;
        return ror32(v, amt);
    }
}

static uint32_t shift_reg(Ctx* c, uint32_t v, unsigned type, uint32_t s, uint32_t* carry) {
    s &= 0xffu;
    *carry = cflag(c);
    if (s == 0) return v;
    switch (type) {
    case 0:
        if (s < 32) { *carry = (v >> (32u - s)) & 1u; return v << s; }
        *carry = s == 32 ? (v & 1u) : 0u;
        return 0;
    case 1:
        if (s < 32) { *carry = (v >> (s - 1u)) & 1u; return v >> s; }
        *carry = s == 32 ? (v >> 31) : 0u;
        return 0;
    case 2:
        if (s < 32) { *carry = (v >> (s - 1u)) & 1u; return (uint32_t)((int32_t)v >> s); }
        *carry = v >> 31;
        return (v & 0x80000000u) ? 0xffffffffu : 0u;
    default:
        if ((s & 31u) == 0) { *carry = v >> 31; return v; }
        *carry = (v >> ((s & 31u) - 1u)) & 1u;
        return ror32(v, s & 31u);
    }
}

/* ---- Saturation helpers ---------------------------------------------- */

static uint32_t sat_add(Ctx* c, uint32_t a, uint32_t b) {
    const int64_t r = (int64_t)(int32_t)a + (int64_t)(int32_t)b;
    if (r > INT32_MAX) { set_q(c); return 0x7fffffffu; }
    if (r < INT32_MIN) { set_q(c); return 0x80000000u; }
    return (uint32_t)r;
}
static uint32_t sat_sub(Ctx* c, uint32_t a, uint32_t b) {
    const int64_t r = (int64_t)(int32_t)a - (int64_t)(int32_t)b;
    if (r > INT32_MAX) { set_q(c); return 0x7fffffffu; }
    if (r < INT32_MIN) { set_q(c); return 0x80000000u; }
    return (uint32_t)r;
}
static int32_t half(uint32_t v, unsigned top) { return (int32_t)(int16_t)(top ? (v >> 16) : v); }

/* ---- ARM ------------------------------------------------------------- */

static int arm_data_processing(Ctx* c, uint32_t i) {
    const unsigned op = (i >> 21) & 15u, s = (i >> 20) & 1u, rn = (i >> 16) & 15u, rd = (i >> 12) & 15u;
    uint32_t op2, carry, a;
    if (i & (1u << 25)) {
        const unsigned rot = ((i >> 8) & 15u) * 2u;
        op2 = ror32(i & 0xffu, rot);
        carry = rot ? op2 >> 31 : cflag(c);
        a = reg(c, rn);
    } else if (i & (1u << 4)) {
        const unsigned rm = i & 15u, rs = (i >> 8) & 15u;
        if (rs == 15) return fail(c, ARMREF_UNPREDICTABLE, "register shift by r15");
        /* A register-specified shift reads r15 as the instruction address + 12. */
        const uint32_t vm = rm == 15 ? c->pc + 12u : c->cpu->r[rm];
        op2 = shift_reg(c, vm, (i >> 5) & 3u, c->cpu->r[rs], &carry);
        a = rn == 15 ? c->pc + 12u : c->cpu->r[rn];
    } else {
        op2 = shift_imm(c, reg(c, i & 15u), (i >> 5) & 3u, (i >> 7) & 31u, &carry);
        a = reg(c, rn);
    }
    if (rd == 15 && s && (op < 8 || op > 11)) return fail(c, ARMREF_UNSUPPORTED, "data processing exception return");
    const int logical_s = s && rd != 15;
    uint32_t r = 0;
    int write = 1;
    const uint32_t saved = c->cpu->cpsr;
    switch (op) {
    case 0: r = a & op2; break;
    case 1: r = a ^ op2; break;
    case 2: r = sub_flags(c, a, op2, 1, s); break;
    case 3: r = sub_flags(c, op2, a, 1, s); break;
    case 4: r = add_flags(c, a, op2, 0, s); break;
    case 5: r = add_flags(c, a, op2, cflag(c), s); break;
    case 6: r = sub_flags(c, a, op2, cflag(c), s); break;
    case 7: r = sub_flags(c, op2, a, cflag(c), s); break;
    case 8: r = a & op2; write = 0; break;
    case 9: r = a ^ op2; write = 0; break;
    case 10: r = sub_flags(c, a, op2, 1, 1); write = 0; break;
    case 11: r = add_flags(c, a, op2, 0, 1); write = 0; break;
    case 12: r = a | op2; break;
    case 13: r = op2; break;
    case 14: r = a & ~op2; break;
    default: r = ~op2; break;
    }
    const int is_logical = op <= 1 || op == 8 || op == 9 || op >= 12;
    if (is_logical && (logical_s || op == 8 || op == 9)) {
        set_nz(c, r);
        set_c(c, carry);
    }
    if (write) {
        if (rd == 15) {
            /* ARMv5: no interworking for data-processing PC writes. */
            if (r & 3u) { c->cpu->cpsr = saved; return fail(c, ARMREF_UNPREDICTABLE, "unaligned ARM PC write"); }
            c->cpu->r[15] = r;
            return -1; /* PC written */
        }
        c->cpu->r[rd] = r;
    } else if (rd != 0 && rd != 15) {
        /* SBZ field; compilers never set it, keep result anyway. */
    }
    return 0;
}

static int arm_multiply(Ctx* c, uint32_t i) {
    const unsigned op = (i >> 21) & 7u, s = (i >> 20) & 1u;
    const unsigned rd = (i >> 16) & 15u, rn = (i >> 12) & 15u, rs = (i >> 8) & 15u, rm = i & 15u;
    if (rd == 15 || rm == 15 || rs == 15 || (op >= 4 && rn == 15) || (op == 1 && rn == 15))
        return fail(c, ARMREF_UNPREDICTABLE, "multiply with r15");
    const uint32_t vm = c->cpu->r[rm], vs = c->cpu->r[rs];
    switch (op) {
    case 0: case 1: {
        uint32_t r = vm * vs;
        if (op == 1) r += c->cpu->r[rn];
        c->cpu->r[rd] = r;
        if (s && armref_v4t) return fail(c, ARMREF_UNPREDICTABLE, "ARMv4 MULS leaves C unpredictable");
        if (s) set_nz(c, r); /* ARMv5: C and V unaffected */
        return 0;
    }
    case 4: case 5: case 6: case 7: {
        /* Long: RdHi = bits 19:16, RdLo = bits 15:12. */
        const unsigned hi = rd, lo = rn;
        if (s && armref_v4t) return fail(c, ARMREF_UNPREDICTABLE, "ARMv4 long multiply S leaves C/V unpredictable");
        if (hi == lo) return fail(c, ARMREF_UNPREDICTABLE, "long multiply RdHi == RdLo");
        uint64_t r;
        if (op & 2u) r = (uint64_t)((int64_t)(int32_t)vm * (int64_t)(int32_t)vs);
        else r = (uint64_t)vm * vs;
        if (op & 1u) r += ((uint64_t)c->cpu->r[hi] << 32) | c->cpu->r[lo];
        c->cpu->r[lo] = (uint32_t)r;
        c->cpu->r[hi] = (uint32_t)(r >> 32);
        if (s) {
            c->cpu->cpsr = (c->cpu->cpsr & ~(ARMREF_N | ARMREF_Z)) | ((uint32_t)(r >> 32) & ARMREF_N) |
                           (r == 0 ? ARMREF_Z : 0u);
        }
        return 0;
    }
    default:
        return fail(c, ARMREF_UNDEFINED, "multiply opcode");
    }
}

/* Miscellaneous space: cond 00010xx0 ... (bit 25 clear) and MSR immediate. */
static int arm_misc(Ctx* c, uint32_t i) {
    const unsigned op = (i >> 21) & 3u, low = (i >> 4) & 15u;
    const unsigned rd = (i >> 12) & 15u, rn = (i >> 16) & 15u, rs = (i >> 8) & 15u, rm = i & 15u;
    if (i & (1u << 25)) goto msr;
    if (low == 0) {
        if (op == 0 || op == 2) { /* MRS */
            if (op == 2) return fail(c, ARMREF_UNSUPPORTED, "MRS SPSR");
            if (rd == 15) return fail(c, ARMREF_UNPREDICTABLE, "MRS to r15");
            c->cpu->r[rd] = c->cpu->cpsr;
            return 0;
        }
        goto msr;
    }
    if (low == 1 && op == 1) { /* BX */
        const uint32_t t = reg(c, rm);
        branch_exchange(c, t);
        return -1;
    }
    if (armref_v4t && (low == 3 || (low == 1 && op == 3) || low == 5 || low == 7 || (low & 9u) == 8u))
        return v5_only(c, "ARMv5 instruction on ARMv4T");
    if (low == 3 && op == 1) { /* BLX register */
        if (rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "BLX r15");
        const uint32_t t = c->cpu->r[rm];
        c->cpu->r[14] = c->pc + 4u;
        branch_exchange(c, t);
        c->info->is_call = 1;
        return -1;
    }
    if (low == 1 && op == 3) { /* CLZ */
        if (rd == 15 || rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "CLZ with r15");
        uint32_t v = c->cpu->r[rm], n = 0;
        while (n < 32 && !(v & 0x80000000u)) { v <<= 1; ++n; }
        c->cpu->r[rd] = n;
        return 0;
    }
    if (low == 5) { /* QADD/QSUB/QDADD/QDSUB */
        if (rd == 15 || rn == 15 || rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "saturating op with r15");
        const uint32_t a = c->cpu->r[rm], b = c->cpu->r[rn];
        uint32_t r;
        switch (op) {
        case 0: r = sat_add(c, a, b); break;
        case 1: r = sat_sub(c, a, b); break;
        case 2: r = sat_add(c, a, sat_add(c, b, b)); break;
        default: r = sat_sub(c, a, sat_add(c, b, b)); break;
        }
        c->cpu->r[rd] = r;
        return 0;
    }
    if (low == 7 && op == 1) return fail(c, ARMREF_UNSUPPORTED, "BKPT");
    if ((low & 9u) == 8u) { /* v5TE signed halfword multiplies: bit7=1, bit4=0 */
        const unsigned x = (i >> 5) & 1u, y = (i >> 6) & 1u;
        /* Field use: Rd = 19:16, Rn = 15:12 (accumulate / RdLo), Rs = 11:8. */
        const unsigned d = rn /* bits 19:16 */, acc = rd /* bits 15:12 */;
        if (d == 15 || rs == 15 || rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "DSP multiply with r15");
        const uint32_t vm = c->cpu->r[rm], vs = c->cpu->r[rs];
        switch (op) {
        case 0: { /* SMLAxy */
            if (acc == 15) return fail(c, ARMREF_UNPREDICTABLE, "SMLA r15");
            const int32_t p = half(vm, x) * half(vs, y);
            const uint32_t a = c->cpu->r[acc];
            const int64_t w = (int64_t)p + (int32_t)a;
            if (w > INT32_MAX || w < INT32_MIN) set_q(c);
            c->cpu->r[d] = (uint32_t)p + a;
            return 0;
        }
        case 1: { /* SMLAWy (x=0) / SMULWy (x=1) */
            const int64_t p = ((int64_t)(int32_t)vm * half(vs, y)) >> 16;
            if (x) { c->cpu->r[d] = (uint32_t)p; return 0; }
            if (acc == 15) return fail(c, ARMREF_UNPREDICTABLE, "SMLAW r15");
            const uint32_t a = c->cpu->r[acc];
            const int64_t w = (int64_t)(int32_t)(uint32_t)p + (int32_t)a;
            if (w > INT32_MAX || w < INT32_MIN) set_q(c);
            c->cpu->r[d] = (uint32_t)p + a;
            return 0;
        }
        case 2: { /* SMLALxy: RdHi = 19:16, RdLo = 15:12 */
            if (acc == 15 || acc == d) return fail(c, ARMREF_UNPREDICTABLE, "SMLAL registers");
            const int64_t p = (int64_t)half(vm, x) * half(vs, y);
            uint64_t r = ((uint64_t)c->cpu->r[d] << 32) | c->cpu->r[acc];
            r += (uint64_t)p;
            c->cpu->r[acc] = (uint32_t)r;
            c->cpu->r[d] = (uint32_t)(r >> 32);
            return 0;
        }
        default: /* SMULxy */
            c->cpu->r[d] = (uint32_t)(half(vm, x) * half(vs, y));
            return 0;
        }
    }
    return fail(c, ARMREF_UNDEFINED, "miscellaneous instruction");
msr: {
        const unsigned r_spsr = (i >> 22) & 1u, mask = (i >> 16) & 15u;
        if (!(i & (1u << 21))) return fail(c, ARMREF_UNDEFINED, "MRS/MSR form");
        if (r_spsr) return fail(c, ARMREF_UNSUPPORTED, "MSR SPSR");
        uint32_t v;
        if (i & (1u << 25)) v = ror32(i & 0xffu, ((i >> 8) & 15u) * 2u);
        else {
            if (rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "MSR from r15");
            v = c->cpu->r[rm];
        }
        uint32_t bytes = 0;
        if (mask & 1u) bytes |= 0x000000ffu;
        if (mask & 2u) bytes |= 0x0000ff00u;
        if (mask & 4u) bytes |= 0x00ff0000u;
        if (mask & 8u) bytes |= 0xff000000u;
        const uint32_t next = (c->cpu->cpsr & ~bytes) | (v & bytes);
        if ((next & 0x1fu) != (c->cpu->cpsr & 0x1fu)) return fail(c, ARMREF_UNSUPPORTED, "MSR mode change");
        if ((next ^ c->cpu->cpsr) & ARMREF_T) return fail(c, ARMREF_UNPREDICTABLE, "MSR writes T");
        c->cpu->cpsr = next;
        return 0;
    }
}

static int arm_extra_load_store(Ctx* c, uint32_t i) {
    const unsigned p = (i >> 24) & 1u, u = (i >> 23) & 1u, imm = (i >> 22) & 1u, w = (i >> 21) & 1u;
    const unsigned l = (i >> 20) & 1u, rn = (i >> 16) & 15u, rd = (i >> 12) & 15u, sh = (i >> 5) & 3u;
    const int wb = !p || w;
    if (!p && w) return fail(c, ARMREF_UNPREDICTABLE, "post-indexed extra load/store with W");
    if (wb && rn == 15) return fail(c, ARMREF_UNPREDICTABLE, "writeback to r15");
    uint32_t off;
    if (imm) off = ((i >> 4) & 0xf0u) | (i & 15u);
    else {
        if ((i & 15u) == 15u) return fail(c, ARMREF_UNPREDICTABLE, "r15 offset");
        off = c->cpu->r[i & 15u];
    }
    const uint32_t base = reg(c, rn);
    const uint32_t moved = u ? base + off : base - off;
    const uint32_t ea = p ? moved : base;
    const int dual = !l && sh >= 2;
    if (dual && armref_v4t) return v5_only(c, "LDRD/STRD on ARMv4T");
    const int is_load = l || sh == 2; /* LDRD lives at L=0, SH=10 */
    if (dual) {
        if (rd & 1u) return fail(c, ARMREF_UNDEFINED, "odd LDRD/STRD register");
        if (rd == 14) return fail(c, ARMREF_UNPREDICTABLE, "LDRD/STRD r14");
        if (is_load && wb && (rn == rd || rn == rd + 1)) return fail(c, ARMREF_UNPREDICTABLE, "LDRD writeback overlap");
        if (is_load && !imm && ((i & 15u) == rd || (i & 15u) == rd + 1))
            return fail(c, ARMREF_UNPREDICTABLE, "LDRD offset overlap");
        if (ea & 7u) c->info->unaligned = 1;
        if (is_load) {
            const uint32_t lo = rd32(c, ea), hi = rd32(c, ea + 4u);
            if (wb) c->cpu->r[rn] = moved;
            c->cpu->r[rd] = lo;
            c->cpu->r[rd + 1] = hi;
        } else {
            wr32(c, ea, c->cpu->r[rd]);
            wr32(c, ea + 4u, c->cpu->r[rd + 1]);
            if (wb) c->cpu->r[rn] = moved;
        }
        return 0;
    }
    if (rd == 15) return fail(c, ARMREF_UNPREDICTABLE, "halfword/signed transfer with r15");
    if (l) {
        if (wb && rn == rd) return fail(c, ARMREF_UNPREDICTABLE, "load writeback to destination");
        uint32_t v;
        if (sh == 1) v = ldrh_val(c, ea);
        else if (sh == 2) v = (uint32_t)(int32_t)(int8_t)rd8(c, ea);
        else v = ldrsh_val(c, ea);
        if (wb) c->cpu->r[rn] = moved;
        c->cpu->r[rd] = v;
    } else {
        wr16(c, ea, c->cpu->r[rd]);
        if (wb) c->cpu->r[rn] = moved;
    }
    return 0;
}

static int arm_single_transfer(Ctx* c, uint32_t i) {
    const unsigned reg_off = (i >> 25) & 1u, p = (i >> 24) & 1u, u = (i >> 23) & 1u, b = (i >> 22) & 1u;
    const unsigned w = (i >> 21) & 1u, l = (i >> 20) & 1u, rn = (i >> 16) & 15u, rd = (i >> 12) & 15u;
    if (!p && w) return fail(c, ARMREF_UNSUPPORTED, "LDRT/STRT");
    const int wb = !p || w;
    if (wb && rn == 15) return fail(c, ARMREF_UNPREDICTABLE, "writeback to r15");
    uint32_t off;
    if (reg_off) {
        const unsigned rm = i & 15u;
        if (rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "r15 offset register");
        uint32_t carry;
        off = shift_imm(c, c->cpu->r[rm], (i >> 5) & 3u, (i >> 7) & 31u, &carry);
    } else off = i & 0xfffu;
    const uint32_t base = reg(c, rn);
    const uint32_t moved = u ? base + off : base - off;
    const uint32_t ea = p ? moved : base;
    if (l) {
        if (wb && rn == rd) return fail(c, ARMREF_UNPREDICTABLE, "load writeback to destination");
        if (b && rd == 15) return fail(c, ARMREF_UNPREDICTABLE, "LDRB to r15");
        const uint32_t v = b ? rd8(c, ea) : ldr_word(c, ea);
        if (wb) c->cpu->r[rn] = moved;
        if (rd == 15) {
            if ((v & 3u) == 2u) return fail(c, ARMREF_UNPREDICTABLE, "LDR PC to unaligned ARM address");
            load_pc(c, v);
            return -1;
        }
        c->cpu->r[rd] = v;
    } else {
        if (b && rd == 15) return fail(c, ARMREF_UNPREDICTABLE, "STRB r15");
        /* STR r15 is implementation defined; the ARM9E family stores address + 12. */
        const uint32_t v = rd == 15 ? c->pc + 12u : c->cpu->r[rd];
        if (b) wr8(c, ea, v); else wr32(c, ea, v);
        if (wb) c->cpu->r[rn] = moved;
    }
    return 0;
}

static int arm_block_transfer(Ctx* c, uint32_t i) {
    const unsigned p = (i >> 24) & 1u, u = (i >> 23) & 1u, s = (i >> 22) & 1u, w = (i >> 21) & 1u;
    const unsigned l = (i >> 20) & 1u, rn = (i >> 16) & 15u, list = i & 0xffffu;
    if (s) return fail(c, ARMREF_UNSUPPORTED, "LDM/STM with S bit");
    if (!list) return fail(c, ARMREF_UNPREDICTABLE, "empty register list");
    if (rn == 15) return fail(c, ARMREF_UNPREDICTABLE, "LDM/STM base r15");
    unsigned count = 0, lowest = 16;
    for (unsigned r = 0; r < 16; ++r)
        if (list & (1u << r)) { ++count; if (lowest == 16) lowest = r; }
    const int base_in = (list >> rn) & 1u;
    if (w && base_in && l) return fail(c, ARMREF_UNPREDICTABLE, "LDM writeback with base in list");
    if (w && base_in && !l && lowest != rn) return fail(c, ARMREF_UNPREDICTABLE, "STM writeback base not lowest");
    const uint32_t base = c->cpu->r[rn];
    uint32_t addr;
    if (u) addr = p ? base + 4u : base;
    else addr = p ? base - 4u * count : base - 4u * count + 4u;
    const uint32_t final = u ? base + 4u * count : base - 4u * count;
    if (l) {
        uint32_t vals[16];
        for (unsigned r = 0; r < 16; ++r)
            if (list & (1u << r)) { vals[r] = rd32(c, addr); addr += 4u; }
        if (w) c->cpu->r[rn] = final;
        for (unsigned r = 0; r < 15; ++r)
            if (list & (1u << r)) c->cpu->r[r] = vals[r];
        if (list & 0x8000u) { load_pc(c, vals[15]); return -1; }
    } else {
        for (unsigned r = 0; r < 16; ++r)
            if (list & (1u << r)) {
                const uint32_t v = r == 15 ? c->pc + 12u : c->cpu->r[r];
                wr32(c, addr, v);
                addr += 4u;
            }
        if (w) c->cpu->r[rn] = final;
    }
    return 0;
}

static int arm_swap(Ctx* c, uint32_t i) {
    const unsigned b = (i >> 22) & 1u, rn = (i >> 16) & 15u, rd = (i >> 12) & 15u, rm = i & 15u;
    if (rn == 15 || rd == 15 || rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "SWP with r15");
    if (rn == rd || rn == rm) return fail(c, ARMREF_UNPREDICTABLE, "SWP base overlap");
    const uint32_t a = c->cpu->r[rn], src = c->cpu->r[rm];
    if (b) {
        const uint32_t old = rd8(c, a);
        wr8(c, a, src);
        c->cpu->r[rd] = old;
    } else {
        const uint32_t old = ldr_word(c, a);
        wr32(c, a, src);
        c->cpu->r[rd] = old;
    }
    return 0;
}

static int arm_execute(Ctx* c, uint32_t i) {
    const unsigned cond = i >> 28;
    if (cond == 15) {
        if (armref_v4t) return v5_only(c, "unconditional space on ARMv4T");
        if ((i & 0x0e000000u) == 0x0a000000u) { /* BLX immediate */
            int32_t off = (int32_t)(i << 8) >> 6;
            off += (int32_t)((i >> 23) & 2u);
            c->cpu->r[14] = c->pc + 4u;
            c->cpu->r[15] = c->pc + 8u + (uint32_t)off;
            c->cpu->cpsr |= ARMREF_T;
            c->info->is_call = 1;
            return -1;
        }
        if ((i & 0x0d70f000u) == 0x0550f000u) return 0; /* PLD: no architectural effect */
        return fail(c, ARMREF_UNDEFINED, "unconditional space");
    }
    if (!cond_pass(c->cpu->cpsr, cond)) return 0;
    const unsigned top = (i >> 25) & 7u;
    switch (top) {
    case 0:
        if ((i & 0x0fc000f0u) == 0x00000090u || (i & 0x0f8000f0u) == 0x00800090u) return arm_multiply(c, i);
        if ((i & 0x0fb00ff0u) == 0x01000090u) return arm_swap(c, i);
        if ((i & 0x90u) == 0x90u) {
            if (((i >> 5) & 3u) == 0) return fail(c, ARMREF_UNDEFINED, "multiply space");
            return arm_extra_load_store(c, i);
        }
        if ((i & 0x01900000u) == 0x01000000u) return arm_misc(c, i);
        return arm_data_processing(c, i);
    case 1:
        if ((i & 0x01900000u) == 0x01000000u) {
            if (i & (1u << 21)) return arm_misc(c, i); /* MSR immediate */
            return fail(c, ARMREF_UNDEFINED, "undefined immediate form");
        }
        return arm_data_processing(c, i);
    case 2: return arm_single_transfer(c, i);
    case 3:
        if (i & 0x10u) return fail(c, ARMREF_UNDEFINED, "media/undefined space");
        return arm_single_transfer(c, i);
    case 4: return arm_block_transfer(c, i);
    case 5: {
        const int32_t off = (int32_t)(i << 8) >> 6;
        if (i & (1u << 24)) { c->cpu->r[14] = c->pc + 4u; c->info->is_call = 1; }
        c->cpu->r[15] = c->pc + 8u + (uint32_t)off;
        return -1;
    }
    case 6: return fail(c, ARMREF_UNSUPPORTED, "coprocessor load/store");
    default:
        if (i & (1u << 24)) {
            c->info->swi = i & 0xffffffu;
            c->info->status = ARMREF_SWI;
            return 0;
        }
        return fail(c, ARMREF_UNSUPPORTED, "coprocessor operation");
    }
}

/* ---- Thumb ----------------------------------------------------------- */

static int thumb_execute(Ctx* c, uint32_t i, uint32_t next) {
    ArmRefCpu* cpu = c->cpu;
    const unsigned top5 = i >> 11;
    uint32_t carry;
    switch (top5) {
    case 0: case 1: case 2: { /* shift by immediate */
        const unsigned rd = i & 7u, rs = (i >> 3) & 7u, amt = (i >> 6) & 31u;
        const uint32_t r = shift_imm(c, cpu->r[rs], top5, amt, &carry);
        cpu->r[rd] = r;
        set_nz(c, r);
        set_c(c, carry);
        return 0;
    }
    case 3: { /* add/subtract register or 3-bit immediate */
        const unsigned rd = i & 7u, rs = (i >> 3) & 7u, rn = (i >> 6) & 7u;
        const uint32_t b = (i & 0x400u) ? rn : cpu->r[rn];
        cpu->r[rd] = (i & 0x200u) ? sub_flags(c, cpu->r[rs], b, 1, 1) : add_flags(c, cpu->r[rs], b, 0, 1);
        return 0;
    }
    case 4: case 5: case 6: case 7: { /* MOV/CMP/ADD/SUB imm8 */
        const unsigned rd = (i >> 8) & 7u, imm = i & 0xffu;
        switch (top5 & 3u) {
        case 0: cpu->r[rd] = imm; set_nz(c, imm); break;
        case 1: sub_flags(c, cpu->r[rd], imm, 1, 1); break;
        case 2: cpu->r[rd] = add_flags(c, cpu->r[rd], imm, 0, 1); break;
        default: cpu->r[rd] = sub_flags(c, cpu->r[rd], imm, 1, 1); break;
        }
        return 0;
    }
    case 8:
        if (!(i & 0x400u)) { /* ALU operations */
            const unsigned op = (i >> 6) & 15u, rd = i & 7u, rs = (i >> 3) & 7u;
            const uint32_t a = cpu->r[rd], b = cpu->r[rs];
            uint32_t r;
            switch (op) {
            case 0: r = a & b; cpu->r[rd] = r; set_nz(c, r); break;
            case 1: r = a ^ b; cpu->r[rd] = r; set_nz(c, r); break;
            case 2: case 3: case 4: case 7: {
                const unsigned type = op == 2 ? 0u : op == 3 ? 1u : op == 4 ? 2u : 3u;
                r = shift_reg(c, a, type, b, &carry);
                cpu->r[rd] = r; set_nz(c, r); set_c(c, carry);
                break;
            }
            case 5: cpu->r[rd] = add_flags(c, a, b, cflag(c), 1); break;
            case 6: cpu->r[rd] = sub_flags(c, a, b, cflag(c), 1); break;
            case 8: set_nz(c, a & b); break;
            case 9: cpu->r[rd] = sub_flags(c, 0, b, 1, 1); break;
            case 10: sub_flags(c, a, b, 1, 1); break;
            case 11: add_flags(c, a, b, 0, 1); break;
            case 12: r = a | b; cpu->r[rd] = r; set_nz(c, r); break;
            case 13:
                if (armref_v4t) return fail(c, ARMREF_UNPREDICTABLE, "ARMv4 Thumb MUL leaves C unpredictable");
                r = a * b; cpu->r[rd] = r; set_nz(c, r); break; /* ARMv5: C unaffected */
            case 14: r = a & ~b; cpu->r[rd] = r; set_nz(c, r); break;
            default: r = ~b; cpu->r[rd] = r; set_nz(c, r); break;
            }
            return 0;
        } else { /* hi register operations / BX / BLX */
            const unsigned op = (i >> 8) & 3u, h1 = (i >> 7) & 1u, h2 = (i >> 6) & 1u;
            const unsigned rd = (i & 7u) | (h1 << 3), rm = ((i >> 3) & 7u) | (h2 << 3);
            const uint32_t vm = reg(c, rm);
            switch (op) {
            case 0: {
                const uint32_t r = reg(c, rd) + vm;
                if (rd == 15) { cpu->r[15] = r & ~1u; return -1; }
                cpu->r[rd] = r;
                return 0;
            }
            case 1:
                if (rd == 15) return fail(c, ARMREF_UNPREDICTABLE, "Thumb CMP r15");
                sub_flags(c, cpu->r[rd], vm, 1, 1);
                return 0;
            case 2:
                if (rd == 15) { cpu->r[15] = vm & ~1u; return -1; }
                cpu->r[rd] = vm;
                return 0;
            default:
                if (h1 && armref_v4t) return v5_only(c, "Thumb BLX on ARMv4T");
                if (h1) { /* BLX register */
                    if (rm == 15) return fail(c, ARMREF_UNPREDICTABLE, "Thumb BLX r15");
                    cpu->r[14] = (c->pc + 2u) | 1u;
                    branch_exchange(c, vm);
                    c->info->is_call = 1;
                    return -1;
                }
                branch_exchange(c, vm);
                return -1;
            }
        }
    case 9: { /* LDR PC-relative */
        const unsigned rd = (i >> 8) & 7u;
        cpu->r[rd] = rd32(c, ((c->pc + 4u) & ~3u) + (i & 0xffu) * 4u);
        return 0;
    }
    case 10: case 11: { /* load/store register offset */
        const unsigned rd = i & 7u, rb = (i >> 3) & 7u, ro = (i >> 6) & 7u, op = (i >> 9) & 7u;
        const uint32_t a = cpu->r[rb] + cpu->r[ro];
        switch (op) {
        case 0: wr32(c, a, cpu->r[rd]); break;
        case 1: wr16(c, a, cpu->r[rd]); break;
        case 2: wr8(c, a, cpu->r[rd]); break;
        case 3: cpu->r[rd] = (uint32_t)(int32_t)(int8_t)rd8(c, a); break;
        case 4: cpu->r[rd] = ldr_word(c, a); break;
        case 5: cpu->r[rd] = ldrh_val(c, a); break;
        case 6: cpu->r[rd] = rd8(c, a); break;
        default: cpu->r[rd] = ldrsh_val(c, a); break;
        }
        return 0;
    }
    case 12: case 13: case 14: case 15: { /* word/byte immediate offset */
        const unsigned rd = i & 7u, rb = (i >> 3) & 7u, imm = (i >> 6) & 31u;
        const int byte = top5 >= 14, load = top5 & 1u;
        const uint32_t a = cpu->r[rb] + (byte ? imm : imm * 4u);
        if (load) cpu->r[rd] = byte ? rd8(c, a) : ldr_word(c, a);
        else if (byte) wr8(c, a, cpu->r[rd]);
        else wr32(c, a, cpu->r[rd]);
        return 0;
    }
    case 16: case 17: { /* halfword immediate offset */
        const unsigned rd = i & 7u, rb = (i >> 3) & 7u;
        const uint32_t a = cpu->r[rb] + ((i >> 6) & 31u) * 2u;
        if (top5 & 1u) cpu->r[rd] = ldrh_val(c, a);
        else wr16(c, a, cpu->r[rd]);
        return 0;
    }
    case 18: case 19: { /* SP-relative */
        const unsigned rd = (i >> 8) & 7u;
        const uint32_t a = cpu->r[13] + (i & 0xffu) * 4u;
        if (top5 & 1u) cpu->r[rd] = ldr_word(c, a);
        else wr32(c, a, cpu->r[rd]);
        return 0;
    }
    case 20: case 21: { /* ADD rd, PC/SP, imm */
        const unsigned rd = (i >> 8) & 7u;
        const uint32_t base = (top5 & 1u) ? cpu->r[13] : ((c->pc + 4u) & ~3u);
        cpu->r[rd] = base + (i & 0xffu) * 4u;
        return 0;
    }
    case 22: case 23:
        if ((i & 0x0f00u) == 0x0000u) { /* ADD/SUB SP */
            const uint32_t off = (i & 0x7fu) * 4u;
            cpu->r[13] = (i & 0x80u) ? cpu->r[13] - off : cpu->r[13] + off;
            return 0;
        }
        if ((i & 0x0600u) == 0x0400u) { /* PUSH/POP */
            const unsigned load = (i >> 11) & 1u, extra = (i >> 8) & 1u, list = i & 0xffu;
            unsigned count = extra;
            for (unsigned r = 0; r < 8; ++r) count += (list >> r) & 1u;
            if (!count) return fail(c, ARMREF_UNPREDICTABLE, "empty PUSH/POP");
            if (!load) {
                uint32_t a = cpu->r[13] - 4u * count;
                const uint32_t final = a;
                for (unsigned r = 0; r < 8; ++r)
                    if (list & (1u << r)) { wr32(c, a, cpu->r[r]); a += 4u; }
                if (extra) wr32(c, a, cpu->r[14]);
                cpu->r[13] = final;
                return 0;
            } else {
                uint32_t a = cpu->r[13], vals[8], pc = 0;
                for (unsigned r = 0; r < 8; ++r)
                    if (list & (1u << r)) { vals[r] = rd32(c, a); a += 4u; }
                if (extra) { pc = rd32(c, a); a += 4u; }
                for (unsigned r = 0; r < 8; ++r)
                    if (list & (1u << r)) cpu->r[r] = vals[r];
                cpu->r[13] = a;
                if (extra) { load_pc(c, pc); return -1; } /* ARMv5 POP {pc} interworks; ARMv4T does not */
                return 0;
            }
        }
        if ((i & 0xff00u) == 0xbe00u) return fail(c, ARMREF_UNSUPPORTED, "BKPT");
        return fail(c, ARMREF_UNDEFINED, "Thumb miscellaneous");
    case 24: case 25: { /* STMIA/LDMIA */
        const unsigned rb = (i >> 8) & 7u, list = i & 0xffu, load = top5 & 1u;
        if (!list) return fail(c, ARMREF_UNPREDICTABLE, "empty Thumb LDM/STM");
        unsigned count = 0, lowest = 8;
        for (unsigned r = 0; r < 8; ++r)
            if (list & (1u << r)) { ++count; if (lowest == 8) lowest = r; }
        const int base_in = (list >> rb) & 1u;
        uint32_t a = cpu->r[rb];
        const uint32_t final = a + 4u * count;
        if (load) {
            uint32_t vals[8];
            for (unsigned r = 0; r < 8; ++r)
                if (list & (1u << r)) { vals[r] = rd32(c, a); a += 4u; }
            if (!base_in) cpu->r[rb] = final; /* base in list: loaded value wins */
            for (unsigned r = 0; r < 8; ++r)
                if (list & (1u << r)) cpu->r[r] = vals[r];
        } else {
            if (base_in && lowest != rb) return fail(c, ARMREF_UNPREDICTABLE, "STMIA base not lowest");
            for (unsigned r = 0; r < 8; ++r)
                if (list & (1u << r)) { wr32(c, a, cpu->r[r]); a += 4u; }
            cpu->r[rb] = final;
        }
        return 0;
    }
    case 26: case 27: { /* conditional branch / SWI */
        const unsigned cond = (i >> 8) & 15u;
        if (cond == 15) { c->info->swi = i & 0xffu; c->info->status = ARMREF_SWI; return 0; }
        if (cond == 14) return fail(c, ARMREF_UNDEFINED, "Thumb B cond 1110");
        if (!cond_pass(cpu->cpsr, cond)) return 0;
        cpu->r[15] = c->pc + 4u + (uint32_t)((int32_t)(int8_t)(i & 0xffu) * 2);
        return -1;
    }
    case 28: { /* B */
        const int32_t off = ((int32_t)(i << 21) >> 21) * 2;
        cpu->r[15] = c->pc + 4u + (uint32_t)off;
        return -1;
    }
    case 29: /* BLX suffix */
        if (armref_v4t) return v5_only(c, "Thumb BLX on ARMv4T");
        /* fall through */
    case 31: { /* BL suffix */
        if (top5 == 29 && (i & 1u)) return fail(c, ARMREF_UNDEFINED, "BLX suffix bit 0");
        uint32_t target = cpu->r[14] + (i & 0x7ffu) * 2u;
        /* For a fused pair the return follows the suffix at pc + 2. */
        const uint32_t suffix_pc = next ? c->pc + 2u : c->pc;
        cpu->r[14] = (suffix_pc + 2u) | 1u;
        if (top5 == 29) { cpu->cpsr &= ~ARMREF_T; target &= ~3u; }
        cpu->r[15] = target;
        c->info->is_call = 1;
        return -1;
    }
    default: /* 30: BL/BLX prefix */
        cpu->r[14] = c->pc + 4u + (uint32_t)(((int32_t)(i << 21) >> 21) << 12);
        if (next) return thumb_execute(c, next, 1);
        return 0;
    }
}

ArmRefStatus armref_step(ArmRefCpu* cpu, const ArmRefBus* bus, ArmRefStep* info) {
    Ctx c;
    ArmRefCpu saved = *cpu;
    memset(info, 0, sizeof *info);
    c.cpu = cpu; c.bus = bus; c.info = info;
    c.pc = cpu->r[15];
    c.thumb = (cpu->cpsr & ARMREF_T) != 0;
    info->pc = c.pc;
    int r;
    unsigned width;
    if (c.thumb) {
        const uint32_t i = bus->fetch(bus->ctx, c.pc, 2) & 0xffffu;
        width = 2;
        info->insn = i;
        /* BL/BLX prefix and suffix are two instructions, as on the ARM946E-S. */
        r = thumb_execute(&c, i, 0);
    } else {
        const uint32_t i = bus->fetch(bus->ctx, c.pc, 4);
        width = 4;
        info->insn = i;
        r = arm_execute(&c, i);
    }
    if (info->status == ARMREF_UNSUPPORTED || info->status == ARMREF_UNPREDICTABLE ||
        info->status == ARMREF_UNDEFINED) {
        *cpu = saved;
        return info->status;
    }
    if (r != -1) cpu->r[15] = c.pc + width;
    return info->status;
}
