/* Self-test for the project's reference ARMv5TE interpreter (tools/difftest/armref.c).
 * Every expected value below was worked out by hand from the ARM Architecture
 * Reference Manual, independently of the translator, so the oracle itself is
 * checked before it is trusted to judge translated code. Authored instructions
 * only; no game data.
 */
#include "armref.h"

#include <stdio.h>
#include <string.h>

static uint8_t mem[0x1000];
static unsigned failures, checks;

static uint32_t rd(void* c, uint32_t a, unsigned n) {
    (void)c;
    uint32_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= (uint32_t)mem[(a + i) & 0xfffu] << (8u * i);
    return v;
}
static void wr(void* c, uint32_t a, uint32_t v, unsigned n) {
    (void)c;
    for (unsigned i = 0; i < n; ++i) mem[(a + i) & 0xfffu] = (uint8_t)(v >> (8u * i));
}
static const ArmRefBus bus = {0, rd, wr, rd};

static void expect(const char* what, uint32_t got, uint32_t want) {
    ++checks;
    if (got != want) {
        ++failures;
        printf("FAIL %s: got 0x%08x want 0x%08x\n", what, got, want);
    }
}

/* Runs one ARM instruction placed at 0x100. */
static ArmRefStatus arm1(ArmRefCpu* c, uint32_t insn) {
    ArmRefStep s;
    wr(0, 0x100, insn, 4);
    c->r[15] = 0x100;
    c->cpsr &= ~ARMREF_T;
    return armref_step(c, &bus, &s);
}
static ArmRefStatus thumb1(ArmRefCpu* c, uint16_t insn) {
    ArmRefStep s;
    wr(0, 0x200, insn, 2);
    c->r[15] = 0x200;
    c->cpsr |= ARMREF_T;
    return armref_step(c, &bus, &s);
}

int main(void) {
    ArmRefCpu c;
    memset(&c, 0, sizeof c);
    c.cpsr = 0x1f;

    /* ADDS r0, r1, r2: 0x7fffffff + 1 -> N and V set, C and Z clear. */
    c.r[1] = 0x7fffffff; c.r[2] = 1;
    arm1(&c, 0xE0910002);
    expect("adds result", c.r[0], 0x80000000u);
    expect("adds flags", c.cpsr & 0xf0000000u, ARMREF_N | ARMREF_V);

    /* SUBS r0, r1, r2: 5 - 5 -> Z and C (no borrow). */
    c.r[1] = 5; c.r[2] = 5;
    arm1(&c, 0xE0510002);
    expect("subs flags", c.cpsr & 0xf0000000u, ARMREF_Z | ARMREF_C);

    /* SBC r0, r1, r2 with C clear: 10 - 3 - 1 = 6. */
    c.cpsr &= ~ARMREF_C; c.r[1] = 10; c.r[2] = 3;
    arm1(&c, 0xE0C10002);
    expect("sbc", c.r[0], 6);

    /* MOVS r0, r1, LSR #32 (encoded #0): result 0, C = bit 31. */
    c.r[1] = 0x80000000u;
    arm1(&c, 0xE1B00021);
    expect("lsr32 result", c.r[0], 0);
    expect("lsr32 carry", c.cpsr & (ARMREF_C | ARMREF_Z), ARMREF_C | ARMREF_Z);

    /* MOVS r0, r1, RRX with C set: 0x80000000 | (3 >> 1), C = 1. */
    c.cpsr |= ARMREF_C; c.r[1] = 3;
    arm1(&c, 0xE1B00061);
    expect("rrx", c.r[0], 0x80000001u);
    expect("rrx carry", (c.cpsr >> 29) & 1u, 1);

    /* MOV r0, r1, LSL r2 with r2 = 33 -> 0; MOVS sets C = 0 for >32. */
    c.r[1] = 0xffffffffu; c.r[2] = 33;
    arm1(&c, 0xE1B00211);
    expect("lsl33", c.r[0], 0);
    expect("lsl33 carry", (c.cpsr >> 29) & 1u, 0);

    /* MOVS r0, r1, ROR r2 with r2 = 32 -> unchanged, C = bit 31. */
    c.r[1] = 0x80000001u; c.r[2] = 32;
    arm1(&c, 0xE1B00271);
    expect("ror32", c.r[0], 0x80000001u);
    expect("ror32 carry", (c.cpsr >> 29) & 1u, 1);

    /* LDR r0, [r1] from address 0x401: aligned word rotated right by 8. */
    wr(0, 0x400, 0x44332211u, 4);
    c.r[1] = 0x401;
    arm1(&c, 0xE5910000);
    expect("ldr rotate", c.r[0], 0x11443322u);

    /* LDRSH r0, [r1] -> sign-extended 0x8001. */
    wr(0, 0x410, 0x8001u, 2);
    c.r[1] = 0x410;
    arm1(&c, 0xE1D100F0);
    expect("ldrsh", c.r[0], 0xffff8001u);

    /* STMDB r13!, {r0, r1, r14}: lowest register at lowest address. */
    c.r[13] = 0x500; c.r[0] = 0xa; c.r[1] = 0xb; c.r[14] = 0xc;
    arm1(&c, 0xE92D4003);
    expect("stmdb sp", c.r[13], 0x4f4);
    expect("stmdb r0", rd(0, 0x4f4, 4), 0xa);
    expect("stmdb lr", rd(0, 0x4fc, 4), 0xc);

    /* LDMIA r13!, {r2, r3, r15}: pop with an odd PC enters Thumb. */
    wr(0, 0x4fc, 0x301u, 4);
    arm1(&c, 0xE8BD800C);
    expect("ldm pc", c.r[15], 0x300);
    expect("ldm thumb", (c.cpsr >> 5) & 1u, 1);
    expect("ldm r2", c.r[2], 0xa);

    /* UMULL r0, r1, r2, r3: 0xffffffff * 2. SMLAL adds signed. */
    c.r[2] = 0xffffffffu; c.r[3] = 2;
    arm1(&c, 0xE0810392);
    expect("umull lo", c.r[0], 0xfffffffeu);
    expect("umull hi", c.r[1], 1);
    arm1(&c, 0xE0E10392); /* SMLAL: += (-1) * 2 */
    expect("smlal lo", c.r[0], 0xfffffffcu);
    expect("smlal hi", c.r[1], 1);

    /* CLZ r0, r1 */
    c.r[1] = 0x00010000u;
    arm1(&c, 0xE16F0F11);
    expect("clz", c.r[0], 15);

    /* QADD r0, r1, r2 saturates and sets Q. */
    c.cpsr &= ~ARMREF_Q; c.r[1] = 0x7fffffff; c.r[2] = 5;
    arm1(&c, 0xE1020051);
    expect("qadd", c.r[0], 0x7fffffffu);
    expect("qadd q", (c.cpsr >> 27) & 1u, 1);

    /* SMULBT r0, r1, r2: low half of r1 * high half of r2 = -2 * 3. */
    c.r[1] = 0x1234fffeu; c.r[2] = 0x00030000u;
    arm1(&c, 0xE16002C1);
    expect("smulbt", c.r[0], 0xfffffffau);

    /* SMLAWB r0, r1, r2, r3: (0x10000 * 3) >> 16 + 4 = 7. */
    c.r[1] = 0x10000u; c.r[2] = 3; c.r[3] = 4;
    arm1(&c, 0xE1203281);
    expect("smlawb", c.r[0], 7);

    /* BL forward: LR = next instruction. */
    arm1(&c, 0xEB000001);
    expect("bl target", c.r[15], 0x10c);
    expect("bl lr", c.r[14], 0x104);

    /* BLX immediate with H = 1: Thumb target at +2. */
    arm1(&c, 0xFB000000);
    expect("blx target", c.r[15], 0x10a);
    expect("blx thumb", (c.cpsr >> 5) & 1u, 1);

    /* Thumb: ADD r0, r1, #3 sets flags; LSL #0 keeps C. */
    c.r[1] = 0xfffffffeu;
    thumb1(&c, 0x1CC8);
    expect("thumb add imm", c.r[0], 1);
    expect("thumb add carry", (c.cpsr >> 29) & 1u, 1);

    /* Thumb LDR r0, [pc, #4] at 0x200: word at (0x204 & ~3) + 4 = 0x208. */
    wr(0, 0x208, 0xcafef00du, 4);
    thumb1(&c, 0x4801);
    expect("thumb ldr pc", c.r[0], 0xcafef00du);

    /* Thumb BL pair (two steps): prefix sets LR, suffix branches. */
    wr(0, 0x200, 0xF000, 2); wr(0, 0x202, 0xF802, 2);
    c.r[15] = 0x200; c.cpsr |= ARMREF_T;
    {
        ArmRefStep s;
        armref_step(&c, &bus, &s);
        expect("bl prefix pc", c.r[15], 0x202);
        armref_step(&c, &bus, &s);
        expect("bl suffix pc", c.r[15], 0x208);
        expect("bl suffix lr", c.r[14], 0x205);
        expect("bl is call", (uint32_t)s.is_call, 1);
    }

    /* Thumb POP {r0, pc} with an even PC returns to ARM (ARMv5). */
    c.r[13] = 0x600;
    wr(0, 0x600, 7, 4); wr(0, 0x604, 0x700, 4);
    thumb1(&c, 0xBD01);
    expect("pop pc", c.r[15], 0x700);
    expect("pop arm", (c.cpsr >> 5) & 1u, 0);

    /* An empty LDM list is reported, not guessed, and leaves state unchanged. */
    c.r[0] = 0x123;
    expect("empty ldm", arm1(&c, 0xE8900000), ARMREF_UNPREDICTABLE);
    expect("empty ldm pc", c.r[15], 0x100);

    /* MCR is outside scope. */
    expect("mcr", arm1(&c, 0xEE070F9A), ARMREF_UNSUPPORTED);

    /* ARMv4T (ARM7) mode: no CLZ; POP {pc} does not interwork; LDRH at an odd
     * address returns the aligned halfword rotated right by 8. */
    armref_v4t = 1;
    armref_armv4_halfwords = 1;
    expect("v4t clz", arm1(&c, 0xE16F0F11), ARMREF_UNDEFINED);
    c.r[13] = 0x600;
    wr(0, 0x600, 7, 4); wr(0, 0x604, 0x701, 4);
    thumb1(&c, 0xBD01);
    expect("v4t pop pc", c.r[15], 0x700);
    expect("v4t pop stays thumb", (c.cpsr >> 5) & 1u, 1);
    wr(0, 0x410, 0xc0e8u, 2);
    c.r[1] = 0x411;
    arm1(&c, 0xE1D100B0); /* LDRH r0, [r1] */
    expect("v4t ldrh odd", c.r[0], 0xe80000c0u);
    armref_v4t = 0;
    armref_armv4_halfwords = 0;
    arm1(&c, 0xE1D100B0);
    expect("v5 ldrh odd", c.r[0], 0xc0e8u);

    printf("armref self-test: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
