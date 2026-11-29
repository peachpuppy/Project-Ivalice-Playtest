/* difftest_native_host.c - runs translator-generated C for one guest function
 * inside the differential-test sandbox.
 *
 * This file supplies the runtime ABI (runtime_arm.h from the pinned
 * translator checkout, included at build time and never copied into this
 * repository) that generated banks call. It models no DS hardware: memory is
 * the sandbox, calls out of the function and SWIs are stubs that log the call
 * and return a seeded r0, and coprocessor/mode/SPSR operations stop the case
 * as unsupported. Timing helpers return fixed costs; cycle counts are not
 * compared.
 *
 * Flag and helper semantics (arm_set_*, runtime_clz, CPSR transfer) are copied
 * from the project runtime's definitions (runtime/ivalice_dev_boot.c on the
 * native development branch) so that the native side runs the same helper
 * code the game build links.
 */
#include "runtime_arm.h"
#include "difftest.h"
#include "difftest_config.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "abi_globals.inc"

/* ---- dispatch table ---------------------------------------------------- */

typedef struct DtEntry { uint32_t addr; uint32_t thumb; void (*fn)(void); } DtEntry;
static DtEntry* g_entries;
static unsigned g_entry_count;

static int entry_cmp(const void* a, const void* b) {
    const DtEntry* x = (const DtEntry*)a; const DtEntry* y = (const DtEntry*)b;
    if (x->addr != y->addr) return x->addr < y->addr ? -1 : 1;
    return (int)x->thumb - (int)y->thumb;
}

static void build_entries(void) {
    unsigned total = 0;
    for (unsigned t = 0; t < DT_DISPATCH_TABLE_COUNT; ++t) total += *DT_DISPATCH_LENS[t];
    g_entries = (DtEntry*)calloc(total ? total : 1u, sizeof(DtEntry));
    if (!g_entries) abort();
    for (unsigned t = 0; t < DT_DISPATCH_TABLE_COUNT; ++t)
        for (unsigned i = 0; i < *DT_DISPATCH_LENS[t]; ++i) {
            const NdsDispatchEntry* e = &DT_DISPATCH_TABLES[t][i];
            g_entries[g_entry_count].addr = e->addr;
            g_entries[g_entry_count].thumb = e->thumb;
            g_entries[g_entry_count].fn = e->fn;
            ++g_entry_count;
        }
    qsort(g_entries, g_entry_count, sizeof(DtEntry), entry_cmp);
}

static void (*lookup(uint32_t pc, uint32_t thumb))(void) {
    if (!g_entries) build_entries();
    unsigned lo = 0, hi = g_entry_count;
    while (lo < hi) {
        const unsigned mid = (lo + hi) / 2u;
        const DtEntry key = {pc, thumb, 0};
        const int c = entry_cmp(&g_entries[mid], &key);
        if (c == 0) return g_entries[mid].fn;
        if (c < 0) lo = mid + 1u; else hi = mid;
    }
    return 0;
}

/* ---- run state ---------------------------------------------------------- */

static DtSandbox* g_sb;
static const DtFunction* g_fn;
static const DtNativeConfig* g_cfg;
static jmp_buf g_stop;
static DtOutcome g_stop_outcome;
static const char* g_stop_reason;
static int g_call_armed;
static uint32_t g_pending[64];
static unsigned g_pending_count;

static void stop(DtOutcome outcome, const char* reason) {
    g_stop_outcome = outcome;
    g_stop_reason = reason;
    longjmp(g_stop, 1);
}

static int inside(uint32_t pc) { return pc >= g_fn->start && pc < g_fn->end; }
static uint32_t cur_thumb(void) { return (g_cpu.cpsr & CPSR_T_BIT) ? 1u : 0u; }

static void stub_call(void) {
    const uint32_t target = g_cpu.R[15] | cur_thumb();
    g_cpu.R[0] = dt_stub_call(g_sb, DT_EV_CALL, target, g_cpu.R);
    /* The stub returns like `bx lr`. */
    const uint32_t lr = g_cpu.R[14];
    if (lr & 1u) { g_cpu.cpsr |= CPSR_T_BIT; g_cpu.R[15] = lr & ~1u; }
    else { g_cpu.cpsr &= ~CPSR_T_BIT; g_cpu.R[15] = lr & ~3u; }
    if (g_pending_count) --g_pending_count;
}

static void run_loop(uint32_t stop_pc);

/* Every guest transfer funnels through here. A transfer that immediately
 * follows runtime_call_push_return is a call (BL/BLX). */
static void transfer(uint32_t pc, int exchange) {
    if (exchange) {
        if (pc & 1u) { g_cpu.cpsr |= CPSR_T_BIT; g_cpu.R[15] = pc & ~1u; }
        else { g_cpu.cpsr &= ~CPSR_T_BIT; g_cpu.R[15] = pc & ~1u; }
    } else {
        g_cpu.R[15] = pc & (cur_thumb() ? ~1u : ~3u);
    }
    if (g_call_armed && !g_cfg->unwind_each) {
        /* Inline mode: the generated body expects the call to have completed
         * when this returns, exactly as with the production host call stack. */
        g_call_armed = 0;
        const uint32_t ret = g_pending_count ? g_pending[g_pending_count - 1u] : 0u;
        if (!inside(g_cpu.R[15])) stub_call();
        else run_loop(ret);
    }
}

/* ---- ABI: bus ------------------------------------------------------------ */

uint32_t bus_read_u32_slow(uint32_t a) { return dt_read(g_sb, a, 4); }
uint16_t bus_read_u16_slow(uint32_t a) { return (uint16_t)dt_read(g_sb, a, 2); }
uint8_t bus_read_u8_slow(uint32_t a) { return (uint8_t)dt_read(g_sb, a, 1); }
void bus_write_u32_slow(uint32_t a, uint32_t v) { dt_write(g_sb, a, v, 4); }
void bus_write_u16_slow(uint32_t a, uint16_t v) { dt_write(g_sb, a, v, 2); }
void bus_write_u8_slow(uint32_t a, uint8_t v) { dt_write(g_sb, a, v, 1); }
void runtime_note_code_write(void) {}
void runtime_note_code_write_pages(const uint32_t* first, uint32_t count) { (void)first; (void)count; }
void runtime_note_live_write(uint32_t a, uint32_t w, uint32_t o, uint32_t n) { (void)a; (void)w; (void)o; (void)n; }
uint64_t* runtime_native_store_epoch(void) { static uint64_t e; return &e; }
uint32_t runtime_native_store_window(void) { return 0; }

/* ---- ABI: timing (fixed costs; not compared) ----------------------------- */

uint32_t runtime_mem_cycles_slow(uint32_t a, uint32_t n, uint32_t s) { (void)a; (void)n; (void)s; return 1; }
uint32_t runtime_code_cycles(uint32_t pc) { (void)pc; return 1; }
uint32_t arm9_refill_cycles(uint32_t t) { (void)t; return 1; }
uint32_t arm7_refill_cycles(uint32_t t) { (void)t; return 1; }
uint32_t arm7_cycle_combine(uint32_t f, uint32_t d, uint32_t l, uint32_t i) { (void)d; (void)l; (void)i; return f; }
uint32_t runtime_mul_cycles(uint32_t o, uint32_t s, uint32_t e) { (void)o; (void)s; (void)e; return 1; }
void arm9_code_fast_invalidate(void) {}
void runtime_tick_slow(uint32_t c) { g_runtime_cycles += c; }
bool runtime_should_yield_slow(void) { return false; }
bool runtime_slice_yield(void) { return false; }
void runtime_clear_fast_limit(void) {}
uint32_t runtime_deferred_cycles(void) { return 0; }
void runtime_deferred_cycles_set(uint32_t c) { (void)c; }
uint32_t runtime_deferred_cycles_take(void) { return 0; }

/* ---- ABI: flags and helpers (copied semantics of the project runtime) ---- */

static void flags(uint32_t mask, uint32_t f) { g_cpu.cpsr = (g_cpu.cpsr & ~mask) | (f & mask); }
void arm_set_nz(uint32_t r) { flags(0xc0000000u, (r & 0x80000000u) | (r == 0 ? 0x40000000u : 0)); }
void arm_set_nzc_logic(uint32_t r, uint32_t carry) { arm_set_nz(r); flags(0x20000000u, (carry & 1u) << 29); }
void arm_set_nzcv_add(uint32_t a, uint32_t b, uint32_t r) {
    arm_set_nz(r);
    flags(0x30000000u, ((uint64_t)a + b > 0xffffffffu ? 0x20000000u : 0) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0));
}
void arm_set_nzcv_sub(uint32_t a, uint32_t b, uint32_t r) {
    arm_set_nz(r);
    flags(0x30000000u, (a >= b ? 0x20000000u : 0) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0));
}
void arm_set_nzcv_adc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) {
    arm_set_nz(r);
    flags(0x30000000u, ((uint64_t)a + b + c > 0xffffffffu ? 0x20000000u : 0) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0));
}
void arm_set_nzcv_sbc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) {
    arm_set_nz(r);
    flags(0x30000000u, ((uint64_t)a >= (uint64_t)b + (1 - c) ? 0x20000000u : 0) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0));
}
int arm_cond_passes(unsigned cond) { return arm_cond_passes_i(cond); }
uint32_t runtime_clz(uint32_t value) {
    unsigned count = 0;
    for (uint32_t bit = 0x80000000u; bit && !(value & bit); bit >>= 1) ++count;
    return count;
}
/* Not referenced by current production banks; standard ARM semantics. */
uint32_t arm_shift_lsl(uint32_t v, uint32_t n, int c) {
    if (c && n) flags(0x20000000u, n <= 32 ? ((v >> (32u - n)) & 1u) << 29 : 0);
    return n < 32 ? v << n : 0;
}
uint32_t arm_shift_lsr(uint32_t v, uint32_t n, int c) {
    if (c && n) flags(0x20000000u, n <= 32 ? ((v >> (n - 1u)) & 1u) << 29 : 0);
    return n < 32 ? v >> n : 0;
}
uint32_t arm_shift_asr(uint32_t v, uint32_t n, int c) {
    if (n >= 32) { if (c) flags(0x20000000u, (v >> 31) << 29); return (v & 0x80000000u) ? 0xffffffffu : 0u; }
    if (c && n) flags(0x20000000u, ((v >> (n - 1u)) & 1u) << 29);
    return n ? (uint32_t)((int32_t)v >> n) : v;
}
uint32_t arm_shift_ror(uint32_t v, uint32_t n, int c) {
    if (!n) return v;
    n &= 31u;
    const uint32_t r = n ? (v >> n) | (v << (32u - n)) : v;
    if (c) flags(0x20000000u, (r >> 31) << 29);
    return r;
}

/* ---- ABI: control transfer ----------------------------------------------- */

void runtime_link_call(NdsLinkSlot* slot) { transfer(slot->target_pc, 1); }
void runtime_link_branch(NdsLinkSlot* slot) { g_call_armed = 0; transfer(slot->target_pc, 1); }
void runtime_link_fallthrough(NdsLinkSlot* slot) { g_call_armed = 0; transfer(slot->target_pc, 1); }
void runtime_dispatch_with_exchange(uint32_t pc) { transfer(pc, 1); }
void runtime_dispatch(uint32_t pc) { transfer(pc, 0); }
void runtime_dispatch_literal_branch(uint32_t pc) { g_call_armed = 0; transfer(pc, 0); }
void runtime_dispatch_literal_call(uint32_t pc) { transfer(pc, 0); }
void runtime_dispatch_literal_fallthrough(uint32_t pc) { g_call_armed = 0; transfer(pc, 0); }
void runtime_dispatch_miss(uint32_t pc) { (void)pc; stop(DT_NATIVE_BAD_ENTRY, "dispatch miss"); }
void runtime_dispatch_bad_entry(uint32_t pc) { (void)pc; stop(DT_NATIVE_BAD_ENTRY, "bad entry"); }
int runtime_inline_leaf_admit(const NdsLinkSlot* s, void (*e)(void)) { (void)s; (void)e; return 0; }
void runtime_discovery_note_static(uint32_t pc, uint32_t t) { (void)pc; (void)t; }
void runtime_live_transfer_slow(uint32_t a, uint32_t b, uint32_t k) { (void)a; (void)b; (void)k; }
void runtime_call_push_return(uint32_t ret) {
    if (g_pending_count < 64u) g_pending[g_pending_count++] = ret;
    g_call_armed = 1;
}
int runtime_call_should_return(uint32_t pc) { (void)pc; return 1; }
void runtime_call_cancel_return(uint32_t ret) { (void)ret; }
void runtime_trace_event_slow(uint32_t k, uint32_t pc, uint32_t a, uint32_t v, uint32_t n) {
    (void)k; (void)pc; (void)a; (void)v; (void)n;
}
void runtime_insn_slow(void) {
    if (g_insn_count[0] + g_insn_count[1] > g_cfg->step_limit) stop(DT_STEP_LIMIT, "step limit");
    if (g_cfg->unwind_each) g_nds_unwinding = 1;
}
void runtime_swi(uint32_t imm) {
    g_cpu.R[0] = dt_stub_call(g_sb, DT_EV_SWI, imm, g_cpu.R);
}
void runtime_irq(uint32_t r) { (void)r; stop(DT_UNSUPPORTED, "irq"); }

/* ---- ABI: PSR, coprocessor, exception return ------------------------------ */

uint32_t runtime_mrs_cpsr(void) { return g_cpu.cpsr; }
uint32_t runtime_mrs_spsr(void) { stop(DT_UNSUPPORTED, "MRS SPSR"); return 0; }
void runtime_msr_cpsr(uint32_t value, uint32_t fields) {
    uint32_t bytes = 0;
    if (fields & 1u) bytes |= 0x000000ffu;
    if (fields & 2u) bytes |= 0x0000ff00u;
    if (fields & 4u) bytes |= 0x00ff0000u;
    if (fields & 8u) bytes |= 0xff000000u;
    const uint32_t next = (g_cpu.cpsr & ~bytes) | (value & bytes);
    if ((next ^ g_cpu.cpsr) & 0x1fu) stop(DT_UNSUPPORTED, "MSR mode change");
    if ((next ^ g_cpu.cpsr) & CPSR_T_BIT) stop(DT_UNPREDICTABLE, "MSR writes T");
    g_cpu.cpsr = next;
}
void runtime_msr_spsr(uint32_t v, uint32_t m) { (void)v; (void)m; stop(DT_UNSUPPORTED, "MSR SPSR"); }
uint32_t runtime_read_user_reg(uint32_t r) { (void)r; stop(DT_UNSUPPORTED, "LDM/STM with S bit"); return 0; }
void runtime_write_user_reg(uint32_t r, uint32_t v) { (void)r; (void)v; stop(DT_UNSUPPORTED, "LDM/STM with S bit"); }
void runtime_coproc_write(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; stop(DT_UNSUPPORTED, "coprocessor operation");
}
uint32_t runtime_coproc_read(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; stop(DT_UNSUPPORTED, "coprocessor operation"); return 0;
}
void runtime_coproc_cdp(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; stop(DT_UNSUPPORTED, "coprocessor operation");
}
void runtime_exception_return(uint32_t pc) { (void)pc; stop(DT_UNSUPPORTED, "data processing exception return"); }
void runtime_restore_cpsr_from_spsr(void) { stop(DT_UNSUPPORTED, "exception return"); }
void runtime_unimplemented_op(const char* op, uint32_t pc) { (void)pc; stop(DT_NATIVE_UNLOWERED, op); }

/* ---- run loop -------------------------------------------------------------- */

static void run_loop(uint32_t stop_pc) {
    for (;;) {
        const uint32_t pc = g_cpu.R[15];
        if (stop_pc && pc == stop_pc) return;
        if (pc == DT_MAGIC_RETURN) {
            if (stop_pc) stop(DT_RETURNED, "returned inside a local call");
            return;
        }
        if (g_pending_count && pc == g_pending[g_pending_count - 1u]) --g_pending_count;
        if (!inside(pc)) {
            if (g_call_armed) { g_call_armed = 0; stub_call(); continue; }
            stop(DT_EXITED, "left the function");
        }
        g_call_armed = 0;
        void (*fn)(void) = lookup(pc, cur_thumb());
        if (!fn) stop(DT_NATIVE_NO_ENTRY, "no generated entry");
        g_nds_unwinding = 0;
        fn();
    }
}

void dt_native_run(const DtFunction* f, const DtCase* c, DtSandbox* s, const DtNativeConfig* cfg, DtResult* out) {
    memset(&g_cpu, 0, sizeof g_cpu);
    memcpy(g_cpu.R, c->r, sizeof c->r);
    g_cpu.cpsr = c->cpsr;
    g_sb = s; g_fn = f; g_cfg = cfg;
    g_call_armed = 0; g_pending_count = 0;
    g_insn_count[0] = g_insn_count[1] = 0;
    g_insn_hook_armed = 1;
    g_runtime_deep_trace = 0;
    g_runtime_live_transfer_trace = 0;
    g_nds_fast_limit = ~0ull;
    g_runtime_cycles = 0;
    g_nds_unwinding = 0;
    /* Fast bus windows stay empty, so every access reaches the sandbox. */
    memset(&g_busf_main, 0, sizeof g_busf_main);
    g_busf_itcm_limit = 0; g_busf_dtcm_limit = 0;
    g_memt_itcm_limit = 0; g_memt_dtcm_size = 0;
    g_cp15_class_ready = 1;
    g_arm9_code_pub_gen = g_cp15_timing_generation = 1;
    g_arm9_code_class_shift = 0; g_arm9_itcm_code_limit = 0;
    out->reason = "";
    out->exit_pc = 0;
    if (setjmp(g_stop) == 0) {
        run_loop(0);
        out->outcome = DT_RETURNED;
    } else {
        out->outcome = g_stop_outcome;
        out->reason = g_stop_reason;
    }
    if (out->outcome == DT_EXITED) out->exit_pc = g_cpu.R[15] | cur_thumb();
    memcpy(out->r, g_cpu.R, sizeof out->r);
    out->cpsr = g_cpu.cpsr;
    out->steps = g_insn_count[0] + g_insn_count[1]; /* ARM7 banks count in slot 1 */
    /* A stopped instruction was counted at its head but did not execute. */
    if (out->outcome == DT_STEP_LIMIT || out->outcome == DT_UNSUPPORTED || out->outcome == DT_NATIVE_UNLOWERED ||
        out->outcome == DT_UNPREDICTABLE)
        if (out->steps) --out->steps;
    if (s->overflow) out->outcome = DT_SANDBOX_FULL;
}
