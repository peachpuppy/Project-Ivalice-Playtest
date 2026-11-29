#ifndef IVALICE_DEV_REGION_CHAIN_H
#define IVALICE_DEV_REGION_CHAIN_H
/* Region-to-region chaining (opt-in IVALICE_DEV_BLOCKS_CHAIN=1, with
 * IVALICE_DEV_BLOCKS=fast or lean). Design: docs/DEV_LOG_REGION_CHAINING_20261125.md.
 * Pure functions only, tested without a game by tests/dev_region_chain_test.c; the
 * runtime that uses them is rb_chain in runtime/dev_region_blocks.inc.
 *
 * In plain words: region code leaves its region every ~8 guest instructions
 * (calls and returns between functions). Each leave goes back to the slice
 * scheduler, whose next turn usually does nothing but check that nothing special
 * is due and select the region that holds the next instruction. Chaining makes
 * exactly those checks at the leave point and, when they all pass, enters that
 * region directly. The run_one_body loop that calls region functions does this as
 * a trampoline (one region returns, the loop calls the next), so C calls never
 * nest.
 *
 * DevChainFacts holds, for the leave point, every decision of slice_run's loop
 * and of run_one_body's turn start that could make the next ordinary turn do
 * anything other than enter a region, plus the region boundary's own exit
 * request. dev_chain_decide continues only when none applies, and names the first
 * one that does (statistics only: every reason means "return to the scheduler",
 * which is always exact). */
#include <stdint.h>

typedef struct DevChainFacts {
    unsigned char exit_request;     /* rb_exit: MMIO write, geometry read, watched code write, mapping change */
    unsigned char frame_changed;    /* a frame completed since the slice started (slice_run ends the slice) */
    unsigned char slice_over;       /* !slice_more: budget, timer, raster or video edge (yield hint off) */
    unsigned char dma_halt_done;    /* a DMA runs (the turn would run it), the CPU is halted or has stopped */
    unsigned char geometry_stalled; /* ARM9 turn start: geometry FIFO stall */
    unsigned char mode_invalid;     /* the turn would stop the run ("invalid CPU mode") */
    unsigned char special_pc;       /* IRQ-return or stop address */
    unsigned char irq_pending;      /* I bit clear and an enabled IRQ is raised: the turn enters the IRQ */
    unsigned char hook;             /* a native-routine hook may act at this PC (rb_hook_maybe) */
    unsigned char no_row;           /* the PC is not a row of the block table: a per-instruction turn */
    unsigned char not_runnable;     /* its region is not validated under the current epochs */
} DevChainFacts;

enum {
    DEV_CHAIN_GO = 0, DEV_CHAIN_EXIT, DEV_CHAIN_FRAME, DEV_CHAIN_SLICE, DEV_CHAIN_DMA_HALT, DEV_CHAIN_STALL,
    DEV_CHAIN_MODE, DEV_CHAIN_PC, DEV_CHAIN_IRQ, DEV_CHAIN_HOOK, DEV_CHAIN_NO_ROW, DEV_CHAIN_NOT_RUNNABLE,
    DEV_CHAIN_REASONS
};

/* DEV_CHAIN_GO, or the first reason (in scheduler order) to return to the scheduler. */
static inline unsigned dev_chain_decide(const DevChainFacts* f) {
    if (f->exit_request) return DEV_CHAIN_EXIT;
    if (f->frame_changed) return DEV_CHAIN_FRAME;
    if (f->slice_over) return DEV_CHAIN_SLICE;
    if (f->dma_halt_done) return DEV_CHAIN_DMA_HALT;
    if (f->geometry_stalled) return DEV_CHAIN_STALL;
    if (f->mode_invalid) return DEV_CHAIN_MODE;
    if (f->special_pc) return DEV_CHAIN_PC;
    if (f->irq_pending) return DEV_CHAIN_IRQ;
    if (f->hook) return DEV_CHAIN_HOOK;
    if (f->no_row) return DEV_CHAIN_NO_ROW;
    if (f->not_runnable) return DEV_CHAIN_NOT_RUNNABLE;
    return DEV_CHAIN_GO;
}

/* dev_chain_decide(f) == DEV_CHAIN_GO for lean facts (frame_changed, slice_over,
 * dma_halt_done, mode_invalid and irq_pending all 0; rb_chain_lean_facts), from the facts
 * that remain: lets a lean hop that goes skip building DevChainFacts (slow frames 2). */
static inline int dev_chain_lean_go(unsigned exit_request, unsigned geometry_stalled, unsigned special_pc, unsigned hook,
                                    unsigned has_row, unsigned runnable) {
    return !exit_request && !geometry_stalled && !special_pc && !hook && has_row && runnable;
}

/* Memo of the block-table search (block_row) for leave targets. The block table
 * is fixed for a run, so a remembered answer is always the search's answer.
 * Direct-mapped; a slot holds the PC, and value = 1 | thumb << 1 | (row + 1) << 2
 * (row + 1 == 0: the PC is not a row). value 0 marks an empty slot. */
#define DEV_CHAIN_SLOT_BITS 12u
#define DEV_CHAIN_SLOTS (1u << DEV_CHAIN_SLOT_BITS)
typedef struct DevChainCache { uint32_t pc[DEV_CHAIN_SLOTS]; uint32_t value[DEV_CHAIN_SLOTS]; } DevChainCache;

static inline unsigned dev_chain_slot(uint32_t pc, unsigned thumb) {
    return (unsigned)(((pc ^ thumb) * 2654435761u) >> (32u - DEV_CHAIN_SLOT_BITS));
}
/* 1 and *row1 = row + 1 (0: no row) when the answer for (pc, thumb) is remembered. */
static inline int dev_chain_probe(const DevChainCache* c, uint32_t pc, unsigned thumb, uint32_t* row1) {
    const unsigned s = dev_chain_slot(pc, thumb);
    const uint32_t v = c->value[s];
    if (!(v & 1u) || c->pc[s] != pc || ((v >> 1) & 1u) != thumb) return 0;
    *row1 = v >> 2;
    return 1;
}
/* Remember the search's answer (row1 = row + 1, or 0). Rows must be below 2^30 - 1. */
static inline void dev_chain_fill(DevChainCache* c, uint32_t pc, unsigned thumb, uint32_t row1) {
    const unsigned s = dev_chain_slot(pc, thumb);
    c->pc[s] = pc;
    c->value[s] = 1u | (thumb & 1u) << 1 | row1 << 2;
}

/* Slow frames 2 (docs/DEV_LOG_SLOW_FRAMES_2_20261126.md): the memo the runtime uses.
 * Every fact a chain hop or a scheduler turn needs about a PC sits in one 32-byte slot,
 * two slots (ways) per 64-byte set, so a lookup touches one cache line instead of the
 * three separate tables of DevChainCache + RbMemo. Two ways keep two PCs that hash to the
 * same set (the old memo kept one), with a "newest in way 0" fill.
 * key = 1 | thumb << 1 | hook << 2 (0: empty); row1 = block row + 1 (0: the PC is not a
 * row); region, fn: that row's region and region function; sel: the bank row the full
 * selector chose when that region was last validated (the runtime keeps it equal to its
 * per-row record, rb_selected). The slot is a cache: every field is computed in full when
 * it is filled, and sel is rewritten whenever its record changes. */
typedef struct DevChainSlot {
    uint32_t pc, key, row1, region;
    void (*fn)(void);
    const void* sel;
} DevChainSlot;
typedef struct DevChainSet { DevChainSlot way[2]; } DevChainSet;
#define DEV_CHAIN_SET_BITS 12u
#define DEV_CHAIN_SETS (1u << DEV_CHAIN_SET_BITS)

/* speed-964 (docs/DEV_LOG_SPEED_964_20261127.md): the _n forms take the number of set bits
 * (IVALICE_DEV_CHAIN_MEMO_BITS, default DEV_CHAIN_SET_BITS); the memo stays a pure cache of
 * the same answers at any size. */
#define DEV_CHAIN_SET_BITS_MIN 8u
#define DEV_CHAIN_SET_BITS_MAX 16u
static inline unsigned dev_chain_set_of_n(uint32_t pc, unsigned thumb, unsigned set_bits) {
    return (unsigned)(((pc ^ thumb) * 2654435761u) >> (32u - set_bits));
}
static inline unsigned dev_chain_set_of(uint32_t pc, unsigned thumb) {
    return dev_chain_set_of_n(pc, thumb, DEV_CHAIN_SET_BITS);
}
static inline int dev_chain_slot_is(const DevChainSlot* s, uint32_t pc, unsigned thumb) {
    return s->pc == pc && (s->key & 3u) == (1u | (thumb & 1u) << 1);
}
/* The slot remembering (pc, thumb), or NULL. */
static inline DevChainSlot* dev_chain_find_n(DevChainSet* sets, unsigned set_bits, uint32_t pc, unsigned thumb) {
    DevChainSet* const s = &sets[dev_chain_set_of_n(pc, thumb, set_bits)];
    if (dev_chain_slot_is(&s->way[0], pc, thumb)) return &s->way[0];
    if (dev_chain_slot_is(&s->way[1], pc, thumb)) return &s->way[1];
    return 0;
}
static inline DevChainSlot* dev_chain_find(DevChainSet* sets, uint32_t pc, unsigned thumb) {
    return dev_chain_find_n(sets, DEV_CHAIN_SET_BITS, pc, thumb);
}
/* A slot for (pc, thumb) that is not remembered yet: the set's way 0 moves to way 1 (the
 * older way 1 is forgotten); way 0 gets the key with hook 0 and the other fields cleared,
 * for the caller to fill. */
static inline DevChainSlot* dev_chain_insert_n(DevChainSet* sets, unsigned set_bits, uint32_t pc, unsigned thumb) {
    DevChainSet* const s = &sets[dev_chain_set_of_n(pc, thumb, set_bits)];
    s->way[1] = s->way[0];
    DevChainSlot* const w = &s->way[0];
    w->pc = pc; w->key = 1u | (thumb & 1u) << 1; w->row1 = 0; w->region = 0; w->fn = 0; w->sel = 0;
    return w;
}
static inline DevChainSlot* dev_chain_insert(DevChainSet* sets, uint32_t pc, unsigned thumb) {
    return dev_chain_insert_n(sets, DEV_CHAIN_SET_BITS, pc, thumb);
}
static inline unsigned dev_chain_slot_hook(const DevChainSlot* s) { return (s->key >> 2) & 1u; }

#endif
