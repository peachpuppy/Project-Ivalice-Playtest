/* Region code (docs/DEV_LOG_REGION_CODE_20261126.md): the header flag updaters
 * (runtime/dev_region_lean.h ivalice_dev_set_*), which --flags region shards inline and the
 * dev boot's arm_set_* now call, against the formulas the dev boot used before (copied
 * below verbatim from ivalice_dev_boot.c, slow-frames-2). Authored inputs only: edge values
 * (0, 1, sign boundaries, all ones, both carry-in values, every incoming flag pattern) and
 * 20 million pseudo-random cases per updater. Build: cl /W4 /WX /O2 /I runtime this file. */
#include <stdint.h>
#include <stdio.h>
typedef struct { uint32_t R[16], cpsr; } Cpu;
Cpu g_cpu;
#include "dev_region_lean.h"

static void flags(uint32_t mask, uint32_t f) { g_cpu.cpsr = (g_cpu.cpsr & ~mask) | (f & mask); }
static void old_nz(uint32_t r) { flags(0xc0000000u, (r & 0x80000000u) | (r == 0 ? 0x40000000u : 0)); }
static void old_nzc_logic(uint32_t r, uint32_t carry) { old_nz(r); flags(0x20000000u, (carry & 1u) << 29); }
static void old_nzcv_add(uint32_t a, uint32_t b, uint32_t r) { old_nz(r); flags(0x30000000u, ((uint64_t)a + b > 0xffffffffu ? 0x20000000u : 0) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }
static void old_nzcv_sub(uint32_t a, uint32_t b, uint32_t r) { old_nz(r); flags(0x30000000u, (a >= b ? 0x20000000u : 0) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }
static void old_nzcv_adc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) { old_nz(r); flags(0x30000000u, ((uint64_t)a + b + c > 0xffffffffu ? 0x20000000u : 0) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }
static void old_nzcv_sbc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) { old_nz(r); flags(0x30000000u, ((uint64_t)a >= (uint64_t)b + (1 - c) ? 0x20000000u : 0) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0)); }

static unsigned long long checks, failures;
static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint32_t next(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }

/* One case: every updater from the same incoming CPSR, with the result values the
 * translator passes (r = a op b) and arbitrary ones (the updaters must not assume them). */
static void one(uint32_t cpsr, uint32_t a, uint32_t b, uint32_t c, uint32_t r) {
    uint32_t want, got;
#define CASE(OLD, NEW) g_cpu.cpsr = cpsr; OLD; want = g_cpu.cpsr; g_cpu.cpsr = cpsr; NEW; got = g_cpu.cpsr; \
    ++checks; if (want != got) { if (++failures < 10) printf("FAIL %s cpsr=%08x a=%08x b=%08x c=%u r=%08x want=%08x got=%08x\n", #NEW, cpsr, a, b, c, r, want, got); }
    CASE(old_nz(r), ivalice_dev_set_nz(r))
    CASE(old_nzc_logic(r, c), ivalice_dev_set_nzc_logic(r, c))
    CASE(old_nzc_logic(r, a), ivalice_dev_set_nzc_logic(r, a))
    CASE(old_nzcv_add(a, b, a + b), ivalice_dev_set_nzcv_add(a, b, a + b))
    CASE(old_nzcv_add(a, b, r), ivalice_dev_set_nzcv_add(a, b, r))
    CASE(old_nzcv_sub(a, b, a - b), ivalice_dev_set_nzcv_sub(a, b, a - b))
    CASE(old_nzcv_sub(a, b, r), ivalice_dev_set_nzcv_sub(a, b, r))
    CASE(old_nzcv_adc(a, b, c, a + b + c), ivalice_dev_set_nzcv_adc(a, b, c, a + b + c))
    CASE(old_nzcv_adc(a, b, c, r), ivalice_dev_set_nzcv_adc(a, b, c, r))
    CASE(old_nzcv_sbc(a, b, c, a - b - (1u - c)), ivalice_dev_set_nzcv_sbc(a, b, c, a - b - (1u - c)))
    CASE(old_nzcv_sbc(a, b, c, r), ivalice_dev_set_nzcv_sbc(a, b, c, r))
#undef CASE
}

int main(void) {
    static const uint32_t edge[] = {0u, 1u, 2u, 0x7FFFFFFEu, 0x7FFFFFFFu, 0x80000000u, 0x80000001u, 0xFFFFFFFEu, 0xFFFFFFFFu, 0x12345678u};
    const unsigned n = (unsigned)(sizeof edge / sizeof edge[0]);
    for (uint32_t flagsin = 0; flagsin < 16u; ++flagsin)
        for (unsigned i = 0; i < n; ++i)
            for (unsigned j = 0; j < n; ++j)
                for (uint32_t c = 0; c < 2u; ++c)
                    for (unsigned k = 0; k < n; ++k)
                        one((flagsin << 28) | 0x1Fu | (c << 5), edge[i], edge[j], c, edge[k]);
    for (unsigned long i = 0; i < 20000000ul; ++i) {
        const uint32_t a = next(), b = (i & 3u) ? next() : next() & 0xFFu, c = next() & 1u;
        one(next(), a, b, c, (i & 1u) ? next() : a ^ b);
    }
    printf("dev_region_flags_test: %llu checks, %llu failures\n", checks, failures);
    return failures != 0;
}
