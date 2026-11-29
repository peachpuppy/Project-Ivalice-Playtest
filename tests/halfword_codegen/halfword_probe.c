#include "runtime_arm.h"
#include "globals.inc"
#include "halfword.h"
#include <stdio.h>
#include <stdlib.h>

static uint16_t sample;
static uint32_t load_address, bus_address, bus_width, bus_reads;

static void unexpected(void) { abort(); }
void runtime_dispatch_bad_entry(uint32_t pc) { (void)pc; unexpected(); }
void runtime_link_fallthrough(NdsLinkSlot *slot) { (void)slot; unexpected(); }
void runtime_insn_slow(void) { unexpected(); }
bool runtime_should_yield_slow(void) { return false; }
void runtime_tick_slow(uint32_t ticks) { (void)ticks; }
uint32_t runtime_code_cycles(uint32_t pc) { (void)pc; return 1; }
uint32_t arm7_cycle_combine(uint32_t flat, uint32_t data, uint32_t load, uint32_t internal) {
    (void)data; (void)load; (void)internal;
    return flat;
}
uint32_t runtime_mem_cycles_slow(uint32_t a, uint32_t width, uint32_t seq) {
    if (width != 2 || seq != 0) unexpected();
    load_address = a;
    return 1;
}
uint16_t bus_read_u16_slow(uint32_t a) {
    ++bus_reads; bus_width = 2; bus_address = a;
    return sample;
}
uint8_t bus_read_u8_slow(uint32_t a) {
    ++bus_reads; bus_width = 1; bus_address = a;
    return (uint8_t)((a & 1) ? sample >> 8 : sample);
}

struct vector { uint16_t half; uint32_t signed_half, arm7_odd_h, arm7_odd_sh; };
static const struct vector vectors[] = {
    {0xaa55, 0xffffaa55u, 0x550000aau, 0xffffffaau},
    {0x7f80, 0x00007f80u, 0x8000007fu, 0x0000007fu},
    {0x8000, 0xffff8000u, 0x00000080u, 0xffffff80u},
    {0x0000, 0, 0, 0}
};

int main(void) {
    void (*const op[])(void) = {
        halfword_arm_unsigned, halfword_arm_signed, halfword_thumb_unsigned, halfword_thumb_signed
    };
    unsigned checks = 0, failures = 0;
    for (unsigned v = 0; v < sizeof(vectors) / sizeof(vectors[0]); ++v) {
        const struct vector *expected = &vectors[v];
        for (unsigned cpu = 0; cpu < 2; ++cpu) {
            for (unsigned insn = 0; insn < 4; ++insn) {
                for (unsigned odd = 0; odd < 2; ++odd) {
                    uint32_t pc = 0x02000000u + 4 * insn;
                    uint32_t ea = 0x02010000u + odd;
                    unsigned thumb = insn >= 2, sign = insn & 1;
                    uint32_t status = 0xb000001fu | (thumb << 5);
                    sample = expected->half;
                    g_nds_active = (NdsCpu)cpu;
                    g_cpu.R[0] = ea - 24;
                    g_cpu.R[1] = ea - (thumb ? 4 : 0);
                    g_cpu.R[2] = 4;
                    g_cpu.R[15] = pc;
                    g_cpu.cpsr = status;
                    g_nds_unwinding = 1;
                    load_address = bus_address = bus_width = bus_reads = 0;
                    op[insn]();
                    uint32_t result = sign ? expected->signed_half : sample;
                    if (cpu == NDS_ARM7 && odd)
                        result = sign ? expected->arm7_odd_sh : expected->arm7_odd_h;
                    unsigned arm7_byte = cpu == NDS_ARM7 && sign && odd;
                    uint32_t observed = g_cpu.R[thumb ? 0 : 2];
                    unsigned pass = observed == result && load_address == ea && bus_reads == 1 &&
                        bus_width == (arm7_byte ? 1u : 2u) && bus_address == (arm7_byte ? ea : ea & ~1u) &&
                        g_cpu.R[15] == pc + (thumb ? 2u : 4u) && g_cpu.cpsr == status;
                    if (!pass) {
                        ++failures;
                        fprintf(stderr, "cpu=%u thumb=%u sign=%u ea=%08x half=%04x got=%08x want=%08x bus=%u@%08x\n",
                            cpu,thumb,sign,ea,sample,observed,result,bus_width,bus_address);
                    }
                    ++checks;
                }
            }
        }
    }
    printf("%u/%u generated halfword cases passed\n", checks - failures, checks);
    return failures ? 1 : 0;
}
