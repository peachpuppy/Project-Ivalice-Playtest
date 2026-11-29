/* Lean region code (stage 2b, step 1): the per-instruction boundary of a
 * stitched region without two runtime calls per instruction.
 * Design and safety argument: docs/DEV_LOG_STAGE2B_LEAN_20261125.md.
 *
 * A region built by tools/prepare_region_blocks.py --lean replaces, in every
 * copied instruction,
 *     if (g_insn_hook_armed) runtime_insn_slow();
 *     ... if (runtime_unwinding() && !ivalice_block_continue()) return;
 * with
 *     if (g_insn_hook_armed) ivalice_lean_pre();
 *     ... if (runtime_unwinding() && !ivalice_lean_continue()) return;
 * Each lean helper does exactly what the runtime call it replaces would do, but
 * inline, and only while the runtime has published that the rare work of the
 * call cannot happen (instruction limit, watchdog sample, memory trace for the
 * prologue; any stop reason of rb_continue for the boundary). Otherwise it makes
 * the original call. The runtime publishes the state below only under
 * IVALICE_DEV_BLOCKS=lean; with any other setting the lean code always makes the
 * original calls, so it behaves exactly like ordinary region code.
 *
 * The runtime (runtime/ivalice_dev_boot.c, dev_region_blocks.inc) includes this
 * header too. Region shards contain a verbatim copy (the stitcher pastes it),
 * with IVALICE_REGION_LEAN_CODE defined so that the inline helpers are compiled.
 * The struct name carries the layout version: a shard built for another layout
 * fails to link instead of misreading the state. */
#ifndef IVALICE_DEV_REGION_LEAN_H
#define IVALICE_DEV_REGION_LEAN_H
#include <stdint.h>

/* One entry of the runtime's recent-instruction ring (diagnostics only). */
typedef struct IvaliceLeanTrace { unsigned cpu, thumb; uint32_t pc; } IvaliceLeanTrace;

typedef struct IvaliceRegionLean {
    /* Boundary fast path allowed: set by rb_lean_arm (dev_region_blocks.inc) only
     * when no stop reason of rb_continue other than the slice clock bound can
     * arise before a slow path clears it again. */
    unsigned char ok;
    /* Prologue fast path allowed (lean mode on; memory trace is off whenever
     * blocks run). */
    unsigned char pre_ok;
    /* The runtime's rb_exit and block_turn_steps live here (macros in
     * ivalice_dev_boot.c), so the fast path reads them directly. */
    unsigned exit;
    unsigned long long turn_steps;
    /* The committed clock of the running CPU must stay below this for the slice
     * to continue (slice_more: clock < budget, timer, raster and video edges). */
    unsigned long long cycle_limit;
    unsigned long long step_limit;   /* the runtime's instruction limit */
    unsigned long long continued;    /* boundaries passed on the fast path */
    unsigned long long* steps;       /* the runtime's statics */
    unsigned long long* thumb_steps;
    unsigned long long* cycles;      /* cycles[2] */
    IvaliceLeanTrace* trace;         /* trace[32] */
} IvaliceRegionLean;
extern IvaliceRegionLean ivalice_region_lean_v1;

/* Tight region code (stage 2b, step 2; prepare_region_blocks.py --tight,
 * docs/DEV_LOG_STAGE2B_TIGHT_20261125.md). The runtime's counters, reached through
 * pointers that are themselves constant (fixed at link time), so the compiler never
 * has to reload a pointer after a store. step_end is the prologue's fast-path bound:
 * the runtime keeps it at 0, or at most at the next instruction-limit / watchdog-
 * sample step (tight_publish in ivalice_dev_boot.c lists what it promises). */
extern unsigned long long* const ivalice_tight_steps;        /* the runtime's steps */
extern unsigned long long* const ivalice_tight_thumb_steps;  /* thumb_steps */
extern unsigned long long* const ivalice_tight_cycles;       /* cycles[2] */
extern IvaliceLeanTrace* const ivalice_tight_trace;          /* trace[32] */
extern unsigned long long ivalice_tight_step_end;

/* Tight2 region code (stage 2b, step 3; prepare_region_blocks.py --tight2,
 * docs/DEV_LOG_STAGE2B_STEP3_20261125.md).
 *
 * 1. The dev boot's timing helpers are constants. ivalice_dev_boot.c defines
 *    runtime_mem_cycles_slow, arm9_refill_cycles, arm7_refill_cycles and
 *    arm7_cycle_combine by calling these functions, so a --tight2 shard that calls
 *    them directly gets the same value by construction (and the compiler can fold it).
 * 2. Loads: the exact RAM fast path (dev_bus_fast.inc, IVALICE_DEV_BUS_FAST=1) read
 *    inline. The runtime's page table and the state bus_fast_read touches live here
 *    (macros in ivalice_dev_boot.c), so region code serves a RAM load exactly as
 *    read_bus would, without the calls in between.
 * 3. Stores call bus_write_u*_slow directly. The translator's inline bus_write_u*
 *    serves an access itself only from a fast window with data, and the dev boot
 *    never gives one data (ivalice_dev_boot.c requires that at setup), so it always
 *    ends in that call. (An inline store path was measured: the larger region
 *    functions made MSVC's code for ALU-heavy regions slower.) */
static inline uint32_t ivalice_dev_mem_cycles(uint32_t a, uint32_t n, uint32_t seq) {
    (void)a; (void)n; (void)seq; return 1u;
}
static inline uint32_t ivalice_dev_refill_cycles(uint32_t target) { (void)target; return 1u; }
static inline uint32_t ivalice_dev_arm7_combine(uint32_t flat, uint32_t d, uint32_t load, uint32_t internal) {
    (void)d; (void)load; (void)internal; return flat;
}
/* The dev boot's flag updaters (region code, docs/DEV_LOG_REGION_CODE_20261126.md).
 * ivalice_dev_boot.c defines arm_set_nz ... arm_set_nzcv_sbc as calls of these, so the
 * value is the same by construction; --flags region shards call these directly, inline,
 * instead of the out-of-line arm_set_* (a call per flag-setting instruction). */
#if defined(_MSC_VER)
#define IVALICE_FLAGS_INLINE static __forceinline
#elif defined(__GNUC__)
#define IVALICE_FLAGS_INLINE static inline __attribute__((always_inline))
#else
#define IVALICE_FLAGS_INLINE static inline
#endif
IVALICE_FLAGS_INLINE void ivalice_dev_flags(uint32_t mask, uint32_t f) { g_cpu.cpsr = (g_cpu.cpsr & ~mask) | (f & mask); }
IVALICE_FLAGS_INLINE void ivalice_dev_set_nz(uint32_t r) {
    ivalice_dev_flags(0xc0000000u, (r & 0x80000000u) | (r == 0 ? 0x40000000u : 0u));
}
IVALICE_FLAGS_INLINE void ivalice_dev_set_nzc_logic(uint32_t r, uint32_t carry) {
    ivalice_dev_set_nz(r); ivalice_dev_flags(0x20000000u, (carry & 1u) << 29);
}
IVALICE_FLAGS_INLINE void ivalice_dev_set_nzcv_add(uint32_t a, uint32_t b, uint32_t r) {
    ivalice_dev_set_nz(r);
    ivalice_dev_flags(0x30000000u, ((uint64_t)a + b > 0xffffffffu ? 0x20000000u : 0u) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0u));
}
IVALICE_FLAGS_INLINE void ivalice_dev_set_nzcv_sub(uint32_t a, uint32_t b, uint32_t r) {
    ivalice_dev_set_nz(r);
    ivalice_dev_flags(0x30000000u, (a >= b ? 0x20000000u : 0u) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0u));
}
IVALICE_FLAGS_INLINE void ivalice_dev_set_nzcv_adc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) {
    ivalice_dev_set_nz(r);
    ivalice_dev_flags(0x30000000u, ((uint64_t)a + b + c > 0xffffffffu ? 0x20000000u : 0u) | ((~(a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0u));
}
IVALICE_FLAGS_INLINE void ivalice_dev_set_nzcv_sbc(uint32_t a, uint32_t b, uint32_t c, uint32_t r) {
    ivalice_dev_set_nz(r);
    ivalice_dev_flags(0x30000000u, ((uint64_t)a >= (uint64_t)b + (1 - c) ? 0x20000000u : 0u) | (((a ^ b) & (a ^ r) & 0x80000000u) ? 0x10000000u : 0u));
}
typedef struct IvaliceBusFast {
    /* Inline load path allowed: set once at setup when IVALICE_DEV_BUS_FAST=1 (not
     * check) and there is no memory trace (then bus_fast_mode is 0). */
    unsigned on;
    unsigned dma;                    /* the runtime's dma_bus */
    unsigned last_width, last_write; /* the runtime's last_bus_* (failure diagnostics) */
    uint32_t last_address, last_value;
    unsigned long long reads;        /* loads served inline (reported with DEV_BUS_FAST reads) */
} IvaliceBusFast;
extern IvaliceBusFast ivalice_bus_fast_v1;
#define IVALICE_BUS_FAST_PAGES 0x4000u
/* The bus fast path's page table (bus_fast_table in dev_bus_fast.inc):
 * [cpu][writing][4 KiB page], NULL unknown, 1 SLOW, else the host page. */
extern uint8_t* ivalice_bus_fast_table[2][2][IVALICE_BUS_FAST_PAGES];

/* Tight4 region code (slow frames; prepare_region_blocks.py --tight4,
 * docs/DEV_LOG_SLOW_FRAMES_20261126.md): the RAM store of an instruction with one store,
 * inline. The runtime keeps here the state its store path (dev_bus_fast.inc,
 * bus_fast_store) touches besides ivalice_bus_fast_v1: the native slice's store count and
 * flag (macros in ivalice_dev_boot.c), the write-generation table and the code-write
 * watch's filter (DevBlockWatch.marked). */
typedef struct IvaliceBusStore {
    unsigned slice_live;             /* the runtime's slice_live */
    unsigned gen_on;                 /* write generations on (gen_mode != 0) */
    unsigned watch_on;               /* the region code-write watch on (rb_fast) */
    unsigned long long slice_writes; /* the runtime's slice_writes */
    unsigned long long writes;       /* stores served inline (reported with DEV_BUS_FAST writes) */
    uint32_t* gen;                   /* DevNativeGenTable.gen, IVALICE_STORE_GEN_SLOTS entries */
    const uint64_t* marked;          /* DevBlockWatch.marked, IVALICE_STORE_WATCH_SLOTS bits */
} IvaliceBusStore;
extern IvaliceBusStore ivalice_bus_store_v1;
#define IVALICE_STORE_GEN_SLOTS 16384u     /* DEV_NATIVE_GEN_SLOTS (checked in the runtime) */
#define IVALICE_STORE_WATCH_SLOTS (1u << 18) /* DEV_BLOCK_WATCH_SLOTS */
#define IVALICE_STORE_WATCH_SHIFT 6u         /* DEV_BLOCK_WATCH_SHIFT */
/* rb_note_write(first, last): the watch's full answer, for a store whose line is marked. */
void ivalice_bus_store_watched(const uint8_t* first, const uint8_t* last);

#ifdef IVALICE_REGION_LEAN_CODE
#if defined(_MSC_VER)
#define IVALICE_LEAN_INLINE static __forceinline
#elif defined(__GNUC__)
#define IVALICE_LEAN_INLINE static inline __attribute__((always_inline))
#else
#define IVALICE_LEAN_INLINE static inline
#endif
/* runtime_insn_slow() without the call: same checks, same ring entry, same
 * counters. The limit check, the 1024-step watchdog sample and everything else
 * rare stay in the original function. */
IVALICE_LEAN_INLINE void ivalice_lean_pre(void) {
    IvaliceRegionLean* const L = &ivalice_region_lean_v1;
    if (L->pre_ok) {
        const unsigned long long s = *L->steps;
        if (s < L->step_limit && (s & 1023u)) {
            IvaliceLeanTrace* const t = &L->trace[s & 31u];
            t->cpu = (unsigned)g_nds_active; t->pc = g_cpu.R[15]; t->thumb = (g_cpu.cpsr >> 5) & 1u;
            *L->steps = s + 1u;
            if (g_cpu.cpsr & 32u) ++*L->thumb_steps;
            g_nds_unwinding = 1u;
            return;
        }
    }
    runtime_insn_slow();
}
/* ivalice_block_continue() without the call: the same commit (a retired
 * instruction costs at least one cycle), then continue only when rb_continue
 * certainly would. Any doubt takes the original call, which repeats nothing
 * that was done here. */
IVALICE_LEAN_INLINE int ivalice_lean_continue(void) {
    IvaliceRegionLean* const L = &ivalice_region_lean_v1;
    if (L->ok && !L->exit) {
        unsigned long long* const clock = &L->cycles[g_nds_active];
        const unsigned long long now = g_runtime_cycles, before = *clock, s = *L->steps;
        if (s == L->turn_steps + 1u && now >= before) {
            const unsigned long long after = now + (now == before);
            if (after < L->cycle_limit) {
                g_runtime_cycles = after; *clock = after;
                L->turn_steps = s; ++L->continued; g_nds_unwinding = 0u;
                return 1;
            }
        }
    }
    return ivalice_block_continue();
}
#ifdef IVALICE_REGION_TIGHT_CODE /* --tight shards only (they use the translator runtime_arm.h names below) */
/* Tight prologue. The stitcher turns
 *     if (runtime_should_yield()) return;
 *     ++g_insn_count[g_nds_active];
 *     if (g_insn_hook_armed) runtime_insn_slow();
 *     ... _code = nds_code_numc(pc, k);
 * into
 *     if (ivalice_tight_pre(pc, thumb)) _code = ivalice_tight_code(pc, k);
 *     else { the four original statements }
 * The fast branch is taken only while steps < step_end, which the runtime
 * publishes only when (tight_publish in ivalice_dev_boot.c) runtime_should_yield()
 * is false here, g_insn_hook_armed is set, runtime_insn_slow() would do nothing but
 * the ring entry and the counts below, and nds_code_numc is in the state that
 * ivalice_tight_code assumes. pc
 * and thumb are this instruction's own: R15 was just set to pc, and region code
 * only reaches a label in the region's mode. */
IVALICE_LEAN_INLINE int ivalice_tight_pre(uint32_t pc, unsigned thumb) {
    const unsigned long long s = *ivalice_tight_steps;
    if (s < ivalice_tight_step_end) {
        IvaliceLeanTrace* const t = &ivalice_tight_trace[s & 31u];
        ++g_insn_count[g_nds_active];
        t->cpu = (unsigned)g_nds_active; t->pc = pc; t->thumb = thumb;
        *ivalice_tight_steps = s + 1u;
        if (thumb) ++*ivalice_tight_thumb_steps;
        g_nds_unwinding = 1u;
        return 1;
    }
    return 0;
}
/* nds_code_numc() in the state the runtime promises while step_end allows the fast
 * prologue: g_arm9_code_pub_gen == g_cp15_timing_generation, no ITCM code window
 * (g_arm9_itcm_code_limit == 0) and class shift 0. Then it stores the PC and returns
 * k & 0xFF (0 for k == 0), which folds to a constant because k is one. */
IVALICE_LEAN_INLINE uint32_t ivalice_tight_code(uint32_t pc, uint32_t k) {
    if (g_nds_active != NDS_ARM9) return runtime_code_cycles(pc);
    g_last_code_pc[0] = pc;
    return k & 0xFFu;
}
/* Tight boundary: runtime_tick(tick) and the lean continue in one step. The
 * stitcher turns
 *     runtime_tick(T); if (runtime_unwinding() && !ivalice_lean_continue()) return;
 * into
 *     { const uint32_t t = T; if (!ivalice_tight_continue(t)) {
 *           runtime_tick(t); if (runtime_unwinding() && !ivalice_block_continue()) return; } }
 * Fast only when ivalice_lean_continue's fast path would be taken after the tick:
 * then runtime_tick would have stored now (now <= after < cycle_limit <=
 * g_nds_fast_limit, which rb_lean_arm guarantees) and the commit moves the clock to
 * after. Otherwise nothing has been changed and the original statements run. */
IVALICE_LEAN_INLINE int ivalice_tight_continue(uint32_t tick) {
    IvaliceRegionLean* const L = &ivalice_region_lean_v1;
    if (L->ok && !L->exit && g_nds_unwinding) {
        unsigned long long* const clock = &ivalice_tight_cycles[g_nds_active];
        const unsigned long long start = g_runtime_cycles, now = start + tick, before = *clock;
        const unsigned long long s = *ivalice_tight_steps;
        if (s == L->turn_steps + 1u && now >= start && now >= before) {
            const unsigned long long after = now + (now == before);
            if (after < L->cycle_limit) {
                g_runtime_cycles = after; *clock = after;
                L->turn_steps = s; ++L->continued; g_nds_unwinding = 0u;
                return 1;
            }
        }
    }
    return 0;
}
#endif
#ifdef IVALICE_REGION_COLD_CODE /* --cold shards only (docs/DEV_LOG_REGION_CODE_20261126.md) */
/* The slow branches of the tight prologue and boundary, out of line. The stitcher turns
 *     else { if (runtime_should_yield()) return; ++g_insn_count[g_nds_active];
 *            if (g_insn_hook_armed) runtime_insn_slow(); _code = nds_code_numc(pc, k); }
 * into
 *     else { const uint64_t _cold = ivalice_cold_pre(pc, k); if (_cold >> 32) return; _code = (uint32_t)_cold; }
 * and
 *     if (!ivalice_tight_continue(t)) { runtime_tick(t); if (runtime_unwinding() && !ivalice_block_continue()) return; }
 * into
 *     if (!ivalice_tight_continue(t) && !ivalice_cold_continue(t)) return;
 * Each function runs exactly the statements it replaces, in their order; a `return` of the
 * original becomes the "return" answer (bit 32 set, or 0), and the caller returns at once.
 * nds_code_numc returns a uint32_t, so bit 32 is never set by a value. Only the host code
 * changes: these branches are rare (step bound, slice bound, any doubt) but were copied into
 * every instruction, and moving them out makes the region functions much smaller. */
#if defined(_MSC_VER)
#define IVALICE_COLD_FN static __declspec(noinline)
#elif defined(__GNUC__)
#define IVALICE_COLD_FN static __attribute__((noinline, cold))
#else
#define IVALICE_COLD_FN static
#endif
IVALICE_COLD_FN uint64_t ivalice_cold_pre(uint32_t pc, uint32_t k) {
    if (runtime_should_yield()) return (uint64_t)1u << 32;
    ++g_insn_count[g_nds_active];
    if (g_insn_hook_armed) runtime_insn_slow();
    return nds_code_numc(pc, k);
}
IVALICE_COLD_FN int ivalice_cold_continue(uint32_t tick) {
    runtime_tick(tick);
    if (runtime_unwinding() && !ivalice_block_continue()) return 0;
    return 1;
}
#endif
#ifdef IVALICE_REGION_TIGHT2_CODE /* --tight2 shards only */
#if !defined(NDS_PROFILE_MEM_TIMING) || defined(NDS_RUNTIME_ABI_SHIMS)
#error "tight2 folds runtime_mem_cycles, which is runtime_mem_cycles_slow only under NDS_PROFILE_MEM_TIMING"
#endif
/* Host bytes of a RAM load the runtime's bus fast path would serve, or NULL.
 * bus_fast_at(0, a, n) with active == g_nds_active (region code of a CPU's bank runs
 * only while that CPU is active; the static-CPU shards rely on it everywhere), except
 * that an unknown page (NULL) is left to the full call, which fills it. */
IVALICE_LEAN_INLINE const uint8_t* ivalice_bus_page(uint32_t a, unsigned n) {
    const IvaliceBusFast* const B = &ivalice_bus_fast_v1;
    if (B->on && !B->dma && a < 0x04000000u && (a & 0xfffu) + n <= 0x1000u) {
        const uint8_t* const page = ivalice_bus_fast_table[g_nds_active][0][a >> 12];
        if ((uintptr_t)page > 1u) return page + (a & 0xfffu);
    }
    return (uint8_t*)0;
}
/* bus_fast_read's effects: last_bus_* and the read count, then the bytes. Otherwise
 * the call the translator's inline bus_read_u* ends in (see 3. above). */
IVALICE_LEAN_INLINE void ivalice_bus_noted_read(uint32_t a, unsigned n) {
    IvaliceBusFast* const B = &ivalice_bus_fast_v1;
    B->last_address = a; B->last_width = n; B->last_write = 0u; B->last_value = 0u; ++B->reads;
}
IVALICE_LEAN_INLINE uint32_t ivalice_bus_read32(uint32_t a) {
    const uint8_t* const p = ivalice_bus_page(a, 4u);
    if (p) { uint32_t v; ivalice_bus_noted_read(a, 4u); memcpy(&v, p, 4); return v; }
    return bus_read_u32_slow(a);
}
IVALICE_LEAN_INLINE uint16_t ivalice_bus_read16(uint32_t a) {
    const uint8_t* const p = ivalice_bus_page(a, 2u);
    if (p) { uint16_t v; ivalice_bus_noted_read(a, 2u); memcpy(&v, p, 2); return v; }
    return bus_read_u16_slow(a);
}
IVALICE_LEAN_INLINE uint8_t ivalice_bus_read8(uint32_t a) {
    const uint8_t* const p = ivalice_bus_page(a, 1u);
    if (p) { ivalice_bus_noted_read(a, 1u); return *p; }
    return bus_read_u8_slow(a);
}
#endif
#ifdef IVALICE_REGION_TIGHT4_CODE /* --tight4 shards only */
/* Host bytes of a RAM store the runtime's store path would serve (a remembered host page;
 * on, no DMA bus, below 0x04000000, inside one page), or NULL: then the call runs, which
 * serves it, fills an unknown page or takes the full path. */
IVALICE_LEAN_INLINE uint8_t* ivalice_bus_wpage(uint32_t a, unsigned n) {
    const IvaliceBusFast* const B = &ivalice_bus_fast_v1;
    if (B->on && !B->dma && a < 0x04000000u && (a & 0xfffu) + n <= 0x1000u) {
        uint8_t* const page = ivalice_bus_fast_table[g_nds_active][1][a >> 12];
        if ((uintptr_t)page > 1u) return page + (a & 0xfffu);
    }
    return (uint8_t*)0;
}
/* bus_fast_store's effects, in its order: last_bus_* and the slice store count before the
 * bytes; after them gen_note_write (write generations: the 4 KiB slots of the first and
 * last byte; the code-write watch: rb_note_write, which does nothing unless a line of the
 * store is marked in the watch's filter) and the count. */
IVALICE_LEAN_INLINE void ivalice_bus_store_pre(uint32_t a, uint32_t v, unsigned n) {
    IvaliceBusFast* const B = &ivalice_bus_fast_v1;
    IvaliceBusStore* const S = &ivalice_bus_store_v1;
    B->last_address = a; B->last_width = n; B->last_write = 1u; B->last_value = v;
    if (S->slice_live) ++S->slice_writes;
}
IVALICE_LEAN_INLINE void ivalice_bus_store_post(const uint8_t* p, unsigned n) {
    IvaliceBusStore* const S = &ivalice_bus_store_v1;
    const uint8_t* const last = p + n - 1u;
    if (S->gen_on) {
        const unsigned g0 = (unsigned)(((uintptr_t)p >> 12) & (IVALICE_STORE_GEN_SLOTS - 1u));
        const unsigned g1 = (unsigned)(((uintptr_t)last >> 12) & (IVALICE_STORE_GEN_SLOTS - 1u));
        ++S->gen[g0];
        if (g1 != g0) ++S->gen[g1];
    }
    if (S->watch_on) {
        const unsigned w0 = (unsigned)(((uintptr_t)p >> IVALICE_STORE_WATCH_SHIFT) & (IVALICE_STORE_WATCH_SLOTS - 1u));
        const unsigned w1 = (unsigned)(((uintptr_t)last >> IVALICE_STORE_WATCH_SHIFT) & (IVALICE_STORE_WATCH_SLOTS - 1u));
        if (((S->marked[w0 >> 6] >> (w0 & 63u)) | (S->marked[w1 >> 6] >> (w1 & 63u))) & 1u) ivalice_bus_store_watched(p, last);
    }
    ++S->writes;
}
IVALICE_LEAN_INLINE void ivalice_bus_write32(uint32_t a, uint32_t v) {
    uint8_t* const p = ivalice_bus_wpage(a, 4u);
    if (p) { ivalice_bus_store_pre(a, v, 4u); memcpy(p, &v, 4); ivalice_bus_store_post(p, 4u); return; }
    bus_write_u32_slow(a, v);
}
IVALICE_LEAN_INLINE void ivalice_bus_write16(uint32_t a, uint16_t v) {
    uint8_t* const p = ivalice_bus_wpage(a, 2u);
    if (p) { ivalice_bus_store_pre(a, v, 2u); memcpy(p, &v, 2); ivalice_bus_store_post(p, 2u); return; }
    bus_write_u16_slow(a, v);
}
IVALICE_LEAN_INLINE void ivalice_bus_write8(uint32_t a, uint8_t v) {
    uint8_t* const p = ivalice_bus_wpage(a, 1u);
    if (p) { ivalice_bus_store_pre(a, v, 1u); *p = v; ivalice_bus_store_post(p, 1u); return; }
    bus_write_u8_slow(a, v);
}
#endif
#endif
#endif
