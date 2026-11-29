#ifndef IVALICE_DEV_NATIVE_SLICE_H
#define IVALICE_DEV_NATIVE_SLICE_H
/* Native slice scheduler policy (opt-in IVALICE_DEV_NATIVE_SLICE=<system ticks>).
 * Design: docs/DESIGN_NATIVE_SLICE_01.md. Pure functions only, so the policy can
 * be tested without a game (tests/dev_native_slice_test.c). The scheduler that
 * uses them lives in runtime/ivalice_dev_boot.c ("Native slice scheduler").
 *
 * Time is in system ticks (33.5 MHz): ARM7 cycles, or ARM9 cycles / 2. */
#include <stdint.h>
#include <string.h>

#define DEV_NATIVE_SLICE_MAX 65536u
#define DEV_NATIVE_SLICE_LINE 2130u
#define DEV_NATIVE_SLICE_LINES 263u
#define DEV_NATIVE_SLICE_VISIBLE 192u
/* The selected 2D renderer latches a visible scanline at this phase (dev_video.cpp). */
#define DEV_NATIVE_SLICE_LATCH 1584u

/* Parse the environment value. Unset, empty, "0" or "off" mean reference mode
 * (*ticks = 0). Otherwise a decimal 1..DEV_NATIVE_SLICE_MAX. Returns 0 when the
 * text is invalid (the caller stops with a clear reason). */
static inline int dev_native_slice_parse(const char* text, unsigned* ticks) {
    *ticks = 0;
    if (!text || !*text || !strcmp(text, "0") || !strcmp(text, "off")) return 1;
    unsigned long value = 0;
    for (const char* p = text; *p; ++p) {
        if (*p < '0' || *p > '9') return 0;
        value = value * 10u + (unsigned long)(*p - '0');
        if (value > DEV_NATIVE_SLICE_MAX) return 0;
    }
    if (!value) return 0;
    *ticks = (unsigned)value;
    return 1;
}

/* Same CPU choice as the reference loop: the CPU whose clock is lower runs;
 * on a tie the ARM9 runs unless its cycle count is odd. Returns 0 (ARM9) or 1. */
static inline unsigned dev_native_slice_choose(uint64_t arm9_cycles, uint64_t arm7_cycles) {
    const uint64_t arm9 = arm9_cycles / 2u;
    return arm9 < arm7_cycles ? 0u : arm9 > arm7_cycles ? 1u : (arm9_cycles & 1u) ? 1u : 0u;
}

/* The next scanline-latch edge strictly after t on a visible line, else the next
 * line start. Raster IRQ edges (HBlank, line start) come from DevRaster itself. */
static inline uint64_t dev_native_slice_video_edge(uint64_t t) {
    const uint64_t line = t / DEV_NATIVE_SLICE_LINE;
    const unsigned phase = (unsigned)(t % DEV_NATIVE_SLICE_LINE);
    const uint64_t start = t - phase;
    const unsigned edge = line % DEV_NATIVE_SLICE_LINES < DEV_NATIVE_SLICE_VISIBLE && phase < DEV_NATIVE_SLICE_LATCH
        ? DEV_NATIVE_SLICE_LATCH : DEV_NATIVE_SLICE_LINE;
    return start > UINT64_MAX - edge ? UINT64_MAX : start + edge;
}

/* Budget end of a slice that starts at `start`: start + ticks, saturating. */
static inline uint64_t dev_native_slice_budget(uint64_t start, unsigned ticks) {
    return start > UINT64_MAX - ticks ? UINT64_MAX : start + ticks;
}

/* May the running CPU, now at `now`, retire another instruction inside this
 * slice? Every bound is "the earliest clock at which a device could need
 * service": the slice budget, this CPU's timer overflow, the raster IRQ edge
 * and the video latch/line edge. Any of them reached ends the slice, so the
 * next turn advances every device exactly as the reference turn would. */
static inline int dev_native_slice_more(uint64_t now, uint64_t budget, uint64_t timer_deadline,
                                        uint64_t raster_edge, uint64_t video_edge) {
    return now < budget && now < timer_deadline && now < raster_edge && now < video_edge;
}

/* ---- Sub-option: halted-CPU jump (IVALICE_DEV_NATIVE_SLICE_HALT=jump) ----
 * The reference lets a halted CPU idle in fixed 64-tick hops. With the jump, it
 * idles in one hop up to the earliest clock at which it could need to wake:
 *   - its own timer overflow;
 *   - the raster IRQ edge (HBlank or line start: also bounds HBlank DMA and frames);
 *   - other_bound: the running other CPU's clock + one slice (IPC from it then
 *     arrives at most one slice late, as for any slice), or a halted other CPU's
 *     own timer overflow, or no bound when the other CPU has stopped;
 *   - busy_cap: now + one slice while a card, SPI or WiFi transfer is in flight.
 * The hop is at least 1 tick and at most max_hop ticks. */
static inline int dev_native_slice_parse_halt(const char* text, unsigned* jump) {
    *jump = 0;
    if (!text || !*text || !strcmp(text, "0") || !strcmp(text, "off")) return 1;
    if (!strcmp(text, "jump") || !strcmp(text, "1")) { *jump = 1; return 1; }
    return 0;
}
/* *which (optional) names the bound that set the hop: 0 own timer, 1 raster
 * edge, 2 other CPU, 3 busy cap, 4 max_hop, 5 a bound already reached (hop 1). */
static inline uint64_t dev_native_slice_halt_hop(uint64_t now, uint64_t own_timer, uint64_t raster_edge,
                                                 uint64_t other_bound, uint64_t busy_cap, uint64_t max_hop,
                                                 unsigned* which) {
    uint64_t end = own_timer;
    unsigned bound = 0;
    if (raster_edge < end) { end = raster_edge; bound = 1; }
    if (other_bound < end) { end = other_bound; bound = 2; }
    if (busy_cap < end) { end = busy_cap; bound = 3; }
    uint64_t hop = end > now ? end - now : 1u;
    if (end <= now) bound = 5;
    if (hop > max_hop) { hop = max_hop; bound = 4; }
    if (which) *which = bound;
    return hop;
}

/* ---- Schedule-changing sub-option: halted-ARM7 skip (IVALICE_DEV_NATIVE_HALT7_SKIP=1) ----
 * NOT bit-identical to the plain slice schedule (docs/DEV_LOG_EVENT_ORDER_20261125.md).
 * Today a halted ARM7 hops at most to the running ARM9's clock + one slice, so every
 * ARM9 slice is followed by one ARM7 hop turn. With the skip, a halted ARM7 that nothing
 * can wake stays where it is while the ARM9 runs slice after slice; it is brought forward
 * in one step when the ARM9's clock reaches the ARM7's own wake bound or something made
 * one of its interrupts pending.
 *
 * The raster model raises an IRQ for a CPU only at these periodic edges (dev_raster.c):
 * VBlank at line 192, HBlank at the CPU's HBlank phase of every line, VCount at the
 * compare line. Next edge strictly after `time` for which both the CPU's DISPSTAT enable
 * bit (control 8/16/32) and its IE bit (0/1/2) are set; UINT64_MAX when none. */
#define DEV_NATIVE_SLICE_FRAME (DEV_NATIVE_SLICE_LINE * DEV_NATIVE_SLICE_LINES)
#define DEV_NATIVE_SLICE_ARM9_HBLANK 1606u
#define DEV_NATIVE_SLICE_ARM7_HBLANK 1613u
static inline uint64_t dev_native_slice_periodic_next(uint64_t time, uint64_t period, uint64_t phase) {
    if (time < phase) return phase;
    const uint64_t k = (time - phase) / period + 1u;
    return k > (UINT64_MAX - phase) / period ? UINT64_MAX : phase + k * period;
}
static inline uint64_t dev_native_slice_raster_next_irq(uint64_t time, uint16_t control, unsigned cpu, uint32_t ie) {
    uint64_t next = UINT64_MAX, t;
    if ((control & 8u) && (ie & 1u)) {
        t = dev_native_slice_periodic_next(time, DEV_NATIVE_SLICE_FRAME, (uint64_t)DEV_NATIVE_SLICE_VISIBLE * DEV_NATIVE_SLICE_LINE);
        if (t < next) next = t;
    }
    if ((control & 16u) && (ie & 2u)) {
        t = dev_native_slice_periodic_next(time, DEV_NATIVE_SLICE_LINE, cpu ? DEV_NATIVE_SLICE_ARM7_HBLANK : DEV_NATIVE_SLICE_ARM9_HBLANK);
        if (t < next) next = t;
    }
    const unsigned target = (control >> 8) | ((control & 0x80u) << 1);
    if ((control & 32u) && (ie & 4u) && target < DEV_NATIVE_SLICE_LINES) {
        t = dev_native_slice_periodic_next(time, DEV_NATIVE_SLICE_FRAME, (uint64_t)target * DEV_NATIVE_SLICE_LINE);
        if (t < next) next = t;
    }
    return next;
}
/* Inputs of one skip decision, taken in the main loop when the reference rule chose the ARM7. */
typedef struct DevNativeHalt7 {
    uint64_t arm9_now, arm7_now;
    uint64_t bound;    /* earliest ARM7 wake source the ARM9's turns do not raise: min(ARM7 timer
                          deadline, next ARM7 raster IRQ edge, WiFi next event) */
    unsigned eligible; /* ARM7 halted, ARM9 running (not halted), neither CPU stopped */
    unsigned busy;     /* an ARM7 DMA channel is armed/running, or an ARM7 card/SPI transfer is in flight */
    unsigned irq;      /* IE7 & IF7 != 0: the ARM7 wakes at its next turn */
} DevNativeHalt7;
enum { DEV_HALT7_NOT_ELIGIBLE, DEV_HALT7_BUSY, DEV_HALT7_IRQ, DEV_HALT7_BOUND, DEV_HALT7_SKIP, DEV_HALT7_WHYS };
/* Returns 1 when the ARM9 should run instead of the ARM7 (the ARM7 stays halted, its clock
 * unchanged). Returns 0 when the ARM7 runs; *catch_to is then the clock to move it to first
 * (idle time, as the hops would have spent): never below arm7_now, never above the ARM9's
 * clock, never past the bound, so the ARM7's own turn still processes its bound event and
 * the ARM7 is not ahead of the ARM9. */
static inline unsigned dev_native_halt7_skip(const DevNativeHalt7* h, uint64_t* catch_to, unsigned* why) {
    *catch_to = h->arm7_now;
    if (!h->eligible) { *why = DEV_HALT7_NOT_ELIGIBLE; return 0; }
    if (h->busy) { *why = DEV_HALT7_BUSY; return 0; }
    if (!h->irq && h->arm9_now < h->bound) { *why = DEV_HALT7_SKIP; return 1; }
    *why = h->irq ? DEV_HALT7_IRQ : DEV_HALT7_BOUND;
    const uint64_t target = h->arm9_now < h->bound ? h->arm9_now : h->bound;
    if (target > h->arm7_now) *catch_to = target;
    return 0;
}
static inline int dev_native_slice_parse_onoff(const char* text, unsigned* on) {
    *on = 0;
    if (!text || !*text || !strcmp(text, "0") || !strcmp(text, "off")) return 1;
    if (!strcmp(text, "1")) { *on = 1; return 1; }
    return 0;
}

/* ---- Sub-option: yield hint (IVALICE_DEV_NATIVE_SLICE_YIELD=ipc|spin|ipc,spin) ----
 * A slice ends early once the running CPU is at or past the other CPU's clock and
 *   - ipc:  it has accessed an IPC register (SYNC, FIFO control/send/receive), or
 *   - spin: it is going round a loop that has written nothing (polling a flag).
 * The other CPU then runs and can answer, instead of the first CPU spinning out
 * the rest of its slice. */
#define DEV_NATIVE_SLICE_YIELD_IPC 1u
#define DEV_NATIVE_SLICE_YIELD_SPIN 2u
static inline int dev_native_slice_parse_yield(const char* text, unsigned* flags) {
    *flags = 0;
    if (!text || !*text || !strcmp(text, "0") || !strcmp(text, "off")) return 1;
    const char* p = text;
    for (;;) {
        const char* end = strchr(p, ',');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n == 3 && !strncmp(p, "ipc", 3)) *flags |= DEV_NATIVE_SLICE_YIELD_IPC;
        else if (n == 4 && !strncmp(p, "spin", 4)) *flags |= DEV_NATIVE_SLICE_YIELD_SPIN;
        else { *flags = 0; return 0; }
        if (!end) return 1;
        p = end + 1;
    }
}
/* IPCSYNC, IPCFIFOCNT, IPCFIFOSEND (0x04000180..0x0400018B) and IPCFIFORECV. */
static inline int dev_native_slice_ipc_address(uint32_t a) {
    return (a >= 0x04000180u && a < 0x0400018Cu) || (a >= 0x04100000u && a < 0x04100004u);
}
/* Spin detector. A backward move of the PC marks a loop head; reaching the same
 * head `threshold` times with no guest write in between is a spin. `step` is the
 * retired-instruction count, so a boundary seen twice is counted once. */
typedef struct DevNativeSliceSpin {
    uint32_t anchor, previous;
    unsigned hits;
    unsigned long long writes, step;
} DevNativeSliceSpin;
static inline void dev_native_slice_spin_reset(DevNativeSliceSpin* s, unsigned long long writes, unsigned long long step) {
    s->anchor = s->previous = UINT32_MAX;
    s->hits = 0;
    s->writes = writes;
    s->step = step;
}
static inline int dev_native_slice_spin_step(DevNativeSliceSpin* s, uint32_t pc, unsigned long long writes,
                                             unsigned long long step, unsigned threshold) {
    if (step == s->step) return 0;
    s->step = step;
    if (writes != s->writes) {
        s->writes = writes;
        s->anchor = UINT32_MAX;
        s->hits = 0;
        s->previous = pc;
        return 0;
    }
    int spin = 0;
    if (pc == s->anchor) spin = ++s->hits >= threshold;
    else if (pc < s->previous) { s->anchor = pc; s->hits = 1; }
    s->previous = pc;
    return spin;
}

/* ---- Write generations (IVALICE_DEV_NATIVE_GEN=1|check) ----
 * Native selection compares an instruction's live code bytes (and listed
 * dependencies) before every instruction. With generations, a MATCH is cached
 * per (CPU, address, mode) together with a generation counter for every host
 * memory page that the compared bytes live in, plus a mapping epoch. While no
 * write has touched those pages and the mapping (CP15 TCM, WRAMCNT) is unchanged,
 * the bytes are unchanged, so the cached answer is exactly the selector's answer.
 * Counters are kept per host 4 KiB page, hashed into a fixed table; two pages
 * sharing a counter only cause extra re-checks, never a missed one. */
#define DEV_NATIVE_GEN_SLOTS 16384u
#define DEV_NATIVE_GEN_PAGES 8u
typedef struct DevNativeGenTable { uint32_t gen[DEV_NATIVE_GEN_SLOTS]; } DevNativeGenTable;
typedef struct DevNativeGenEntry {
    const void* selected;              /* NULL: empty */
    uint32_t pc, epoch;
    uint8_t thumb, count;
    uint16_t slot[DEV_NATIVE_GEN_PAGES];
    uint32_t gen[DEV_NATIVE_GEN_PAGES];
} DevNativeGenEntry;
static inline int dev_native_gen_parse(const char* text, unsigned* mode) {
    *mode = 0;
    if (!text || !*text || !strcmp(text, "0") || !strcmp(text, "off")) return 1;
    if (!strcmp(text, "1")) { *mode = 1; return 1; }
    if (!strcmp(text, "check")) { *mode = 2; return 1; }
    return 0;
}
static inline unsigned dev_native_gen_slot(const void* p) {
    return (unsigned)(((uintptr_t)p >> 12) & (DEV_NATIVE_GEN_SLOTS - 1u));
}
/* Every write path calls this for the first and last byte it writes. */
static inline void dev_native_gen_bump(DevNativeGenTable* t, const void* first, const void* last) {
    const unsigned a = dev_native_gen_slot(first), b = dev_native_gen_slot(last);
    ++t->gen[a];
    if (b != a) ++t->gen[b];
}
static inline void dev_native_gen_begin(DevNativeGenEntry* e, uint32_t pc, unsigned thumb, uint32_t epoch) {
    e->selected = NULL; e->pc = pc; e->thumb = (uint8_t)thumb; e->epoch = epoch; e->count = 0;
}
/* Record the host bytes [first, last] (one contiguous host chunk). Returns 0
 * when the entry has no room (then it must not be used). */
static inline int dev_native_gen_add(DevNativeGenEntry* e, const DevNativeGenTable* t, const void* first, const void* last) {
    const unsigned slots[2] = {dev_native_gen_slot(first), dev_native_gen_slot(last)};
    for (unsigned k = 0; k < 2; ++k) {
        unsigned j = 0;
        while (j < e->count && e->slot[j] != slots[k]) ++j;
        if (j < e->count) continue;
        if (e->count == DEV_NATIVE_GEN_PAGES) return 0;
        e->slot[e->count] = (uint16_t)slots[k];
        e->gen[e->count] = t->gen[slots[k]];
        ++e->count;
    }
    return 1;
}
static inline int dev_native_gen_valid(const DevNativeGenEntry* e, const DevNativeGenTable* t, uint32_t pc,
                                       unsigned thumb, uint32_t epoch) {
    if (!e->selected || e->pc != pc || e->thumb != thumb || e->epoch != epoch) return 0;
    for (unsigned j = 0; j < e->count; ++j)
        if (t->gen[e->slot[j]] != e->gen[j]) return 0;
    return 1;
}
static inline unsigned dev_native_gen_index(uint32_t pc, unsigned entries) {
    return (unsigned)((pc >> 1) * 2654435761u >> 7) & (entries - 1u);
}

#endif
