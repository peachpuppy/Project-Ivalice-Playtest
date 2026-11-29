/* Project-owned numeric-leaf execution harness. No interpreter or DS runner.
 * Generated configuration, ABI global bindings and reference cases stay local.
 * Unexpected hardware, timing slow paths or dispatch always terminate the test.
 */
#include "runtime_arm.h"
#include "probe_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi_globals.inc"

typedef struct ProbeCase { uint32_t r0, r1, expected, flags; } ProbeCase;
static const ProbeCase cases[] = {
#include "reference_cases.inc"
};

static void forbidden(const char* service) {
    fprintf(stderr, "FORBIDDEN_SERVICE: %s\n", service);
    exit(86);
}

/* These helpers implement the register-only ABI. Timing is test bookkeeping,
 * not a claim of DS clock/interrupt correctness. There is no scheduled hardware.
 */
uint32_t arm9_refill_cycles(uint32_t target) {
    if (target != PROBE_RETURN_PC) forbidden("unexpected branch target");
    return 1u;
}
int runtime_call_should_return(uint32_t target) {
    if (target != PROBE_RETURN_PC) forbidden("unexpected function return");
    return 1;
}
static void require_no_carry(int update) {
    if (update) forbidden("flag-changing shift outside leaf contract");
}
uint32_t arm_shift_lsl(uint32_t value, uint32_t count, int update) {
    require_no_carry(update);
    return count < 32u ? value << count : 0u;
}
uint32_t arm_shift_lsr(uint32_t value, uint32_t count, int update) {
    require_no_carry(update);
    return count < 32u ? value >> count : 0u;
}
uint32_t arm_shift_asr(uint32_t value, uint32_t count, int update) {
    require_no_carry(update);
    if (!count) return value;
    if (count >= 32u) return value & 0x80000000u ? UINT32_MAX : 0u;
    return (value >> count) | (value & 0x80000000u ? UINT32_MAX << (32u-count) : 0u);
}
uint32_t arm_shift_ror(uint32_t value, uint32_t count, int update) {
    require_no_carry(update);
    count &= 31u;
    return count ? (value >> count) | (value << (32u-count)) : value;
}

/* Linkable tripwires are required even when a generated conditional path is
 * not taken. They fail rather than inventing missing runtime behavior.
 */
void runtime_tick_slow(uint32_t cycles) { (void)cycles; forbidden("cycle budget exceeded"); }
bool runtime_should_yield_slow(void) { forbidden("yield slow path"); return true; }
uint32_t runtime_code_cycles(uint32_t pc) { (void)pc; forbidden("code timing slow path"); return 0; }
void runtime_insn_slow(void) { forbidden("instruction trace hook"); }
void runtime_dispatch_with_exchange(uint32_t pc) { (void)pc; forbidden("external dispatch"); }
void runtime_dispatch(uint32_t pc) { (void)pc; forbidden("external dispatch"); }
void runtime_dispatch_miss(uint32_t pc) { (void)pc; forbidden("dispatch miss"); }
void runtime_dispatch_bad_entry(uint32_t pc) { (void)pc; forbidden("bad entry"); }
void runtime_link_fallthrough(NdsLinkSlot* slot) { (void)slot; forbidden("function fallthrough"); }
void runtime_live_transfer_slow(uint32_t from, uint32_t to, uint32_t kind) {
    (void)from; (void)to; (void)kind; forbidden("transfer trace hook");
}
void runtime_unimplemented_op(const char* op, uint32_t pc) {
    (void)op; (void)pc; forbidden("unimplemented operation");
}
uint32_t bus_read_u32_slow(uint32_t address) {
    (void)address; forbidden("memory access"); return 0;
}
uint16_t bus_read_u16_slow(uint32_t address) {
    (void)address; forbidden("memory access"); return 0;
}
uint8_t bus_read_u8_slow(uint32_t address) {
    (void)address; forbidden("memory access"); return 0;
}
void bus_write_u32_slow(uint32_t a, uint32_t v) { (void)a; (void)v; forbidden("memory access"); }
void bus_write_u16_slow(uint32_t a, uint16_t v) { (void)a; (void)v; forbidden("memory access"); }
void bus_write_u8_slow(uint32_t a, uint8_t v) { (void)a; (void)v; forbidden("memory access"); }

int main(int argc, char** argv) {
    const int wrong_answer = argc == 2 && strcmp(argv[1], "--wrong-answer-control") == 0;
    if (argc == 2 && strcmp(argv[1], "--forbidden-service-control") == 0) {
        return (int)bus_read_u32_slow(0x04000000u);
    }
    void (*entry)(void) = NULL;
    for (unsigned i=0; i<PROBE_DISPATCH_LEN; ++i) {
        if (PROBE_DISPATCH[i].addr == PROBE_ENTRY && PROBE_DISPATCH[i].thumb == 0u) {
            if (entry) return 3;
            entry = PROBE_DISPATCH[i].fn;
        }
    }
    if (!entry) return 3;
    const unsigned count = sizeof(cases) / sizeof(cases[0]);
    for (unsigned i=0; i<count; ++i) {
        memset(&g_cpu, 0, sizeof(g_cpu));
        for (unsigned r=0; r<16; ++r) g_cpu.R[r] = 0x13570000u + r;
        g_cpu.R[0]=cases[i].r0; g_cpu.R[1]=cases[i].r1;
        g_cpu.R[14]=PROBE_RETURN_PC; g_cpu.R[15]=PROBE_ENTRY;
        g_cpu.cpsr=cases[i].flags | 0x1fu;
        const ArmCpuState before=g_cpu;
        g_insn_count[0]=g_insn_count[1]=0;
        g_runtime_cycles=0; g_nds_fast_limit=128; g_nds_unwinding=0;
        g_arm9_code_pub_gen=g_cp15_timing_generation=1;
        g_arm9_code_class_shift=0; g_arm9_itcm_code_limit=0;
        entry();
        ArmCpuState expected=before;
        expected.R[0]=cases[i].expected ^ (wrong_answer && i==0 ? 1u : 0u);
        expected.R[15]=PROBE_RETURN_PC;
        if (memcmp(&expected, &g_cpu, sizeof(expected)) != 0 ||
            g_insn_count[0] != PROBE_INSTRUCTIONS || g_insn_count[1] != 0 ||
            g_nds_unwinding) {
            fprintf(stderr, "RESULT_MISMATCH case=%u\n", i);
            return 2;
        }
    }
    printf("NATIVE_LEAF_PASS cases=%u instructions_per_case=%u interpreter_linked=0\n", count, PROBE_INSTRUCTIONS);
    return 0;
}
