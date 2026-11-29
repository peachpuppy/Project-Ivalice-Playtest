#ifndef IVALICE_DEV_BLOCK_WATCH_H
#define IVALICE_DEV_BLOCK_WATCH_H
/* Whole-function (region) block execution: code-write watch and region state.
 * Design: docs/DESIGN_REGION_BLOCKS_01.md. Pure functions only, so they can be
 * tested without a game (tests/dev_block_watch_test.c); the runtime that uses
 * them is runtime/dev_region_blocks.inc.
 *
 * A region is a group of guest instructions stitched into one C function. It may
 * run without per-instruction selection only after every instruction in it was
 * selected once by the ordinary selector (exactly the row it was built from), and
 * only while none of the host bytes that selection compared has been written
 * since and the memory mapping (CP15 TCM, WRAMCNT) is unchanged.
 *
 * The watch records, per 64-byte host line (hashed into a fixed table), WHICH
 * BYTES of the line hold validated code bytes and which region owns them. A guest
 * write invalidates a region only if it touches one of those exact bytes, so data
 * that shares a line with code (common in ARM7 work RAM) does not. A write to
 * bytes watched by two regions marks all regions stale (a global epoch bump).
 *
 * Each slot also keeps the line it watches as a tag, so a write to a different
 * line that hashes to the same slot is ignored. Only when two watched lines share
 * a slot does the slot answer for either line, with the union of their byte masks
 * (extra re-validation, never a missed write). Before 2026-11-25 there was no tag,
 * and a frequently written data line that happened to share a slot with a watched
 * code line forced re-validation on every write (one run: 96.8 M watch hits, 60%
 * slower). */
#include <stdint.h>
#include <stddef.h>

#define DEV_BLOCK_WATCH_SLOTS (1u << 18)
#define DEV_BLOCK_WATCH_SHIFT 6u
#define DEV_BLOCK_WATCH_MULTI 0xFFFFFFFFu
#define DEV_BLOCK_WATCH_ANY UINTPTR_MAX   /* tag: two watched lines share the slot */

enum { DEV_REGION_UNKNOWN = 0, DEV_REGION_VALID = 1, DEV_REGION_FAILED = 2 };

typedef struct DevBlockWatchLine {
    uint64_t bytes;   /* bit i: byte i of the 64-byte line is a validated byte */
    uintptr_t tag;    /* watched host line (address >> SHIFT), 0 none, ANY shared */
    uint32_t owner;   /* region index + 1, DEV_BLOCK_WATCH_MULTI, or 0 */
    uint32_t reserved;
} DevBlockWatchLine;
/* `marked` is a 32 KiB filter: a write reads `line` only when its slot holds
 * watched bytes, so ordinary data writes cost one cache-resident bit test. */
typedef struct DevBlockWatch {
    uint64_t marked[DEV_BLOCK_WATCH_SLOTS / 64u];
    DevBlockWatchLine line[DEV_BLOCK_WATCH_SLOTS];
} DevBlockWatch;
/* Per-region validity: state plus the epochs it was decided under. */
typedef struct DevRegionState { uint8_t state; uint32_t map_epoch, watch_epoch; } DevRegionState;

static inline unsigned dev_block_watch_slot(const void* p) {
    return (unsigned)(((uintptr_t)p >> DEV_BLOCK_WATCH_SHIFT) & (DEV_BLOCK_WATCH_SLOTS - 1u));
}
/* Bits lo..hi (0..63) of a line mask. */
static inline uint64_t dev_block_watch_bits(unsigned lo, unsigned hi) {
    const uint64_t upto = hi >= 63u ? ~(uint64_t)0 : (((uint64_t)1 << (hi + 1u)) - 1u);
    return upto & ~(((uint64_t)1 << lo) - 1u);
}
/* Mark the host bytes [first, last] (one contiguous chunk) as watched by region r. */
static inline void dev_block_watch_mark(DevBlockWatch* w, const void* first, const void* last, uint32_t r) {
    const uintptr_t f = (uintptr_t)first, l = (uintptr_t)last;
    for (uintptr_t line = f >> DEV_BLOCK_WATCH_SHIFT; line <= (l >> DEV_BLOCK_WATCH_SHIFT); ++line) {
        const uintptr_t start = line << DEV_BLOCK_WATCH_SHIFT;
        const unsigned lo = f > start ? (unsigned)(f - start) : 0u;
        const unsigned hi = l < start + 63u ? (unsigned)(l - start) : 63u;
        const unsigned slot = (unsigned)(line & (DEV_BLOCK_WATCH_SLOTS - 1u));
        DevBlockWatchLine* e = &w->line[slot];
        if (e->owner == 0) e->owner = r + 1u;
        else if (e->owner != r + 1u) e->owner = DEV_BLOCK_WATCH_MULTI;
        if (e->tag == 0) e->tag = line;
        else if (e->tag != line) e->tag = DEV_BLOCK_WATCH_ANY;
        e->bytes |= dev_block_watch_bits(lo, hi);
        w->marked[slot >> 6] |= (uint64_t)1 << (slot & 63u);
    }
}
static inline int dev_block_watch_marked(const DevBlockWatch* w, unsigned slot) {
    return (int)((w->marked[slot >> 6] >> (slot & 63u)) & 1u);
}
/* Owner of the watched bytes that [first, last] (at most two lines) writes over:
 * 0 when it touches no watched byte, region index + 1 for one region, or
 * DEV_BLOCK_WATCH_MULTI when the touched bytes belong to more than one region. */
static inline uint32_t dev_block_watch_hit(const DevBlockWatch* w, const void* first, const void* last) {
    const uintptr_t f = (uintptr_t)first, l = (uintptr_t)last;
    uint32_t result = 0;
    for (uintptr_t line = f >> DEV_BLOCK_WATCH_SHIFT; line <= (l >> DEV_BLOCK_WATCH_SHIFT); ++line) {
        const unsigned slot = (unsigned)(line & (DEV_BLOCK_WATCH_SLOTS - 1u));
        if (!dev_block_watch_marked(w, slot)) continue;
        const DevBlockWatchLine* e = &w->line[slot];
        if (e->tag != line && e->tag != DEV_BLOCK_WATCH_ANY) continue;   /* another line hashed here */
        const uintptr_t start = line << DEV_BLOCK_WATCH_SHIFT;
        const unsigned lo = f > start ? (unsigned)(f - start) : 0u;
        const unsigned hi = l < start + 63u ? (unsigned)(l - start) : 63u;
        if (!(e->bytes & dev_block_watch_bits(lo, hi))) continue;
        if (!result) result = e->owner;
        else if (result != e->owner) result = DEV_BLOCK_WATCH_MULTI;
    }
    return result;
}
/* A region may run when it was validated under the current epochs. */
static inline int dev_region_runnable(const DevRegionState* s, uint32_t map_epoch, uint32_t watch_epoch) {
    return s->state == DEV_REGION_VALID && s->map_epoch == map_epoch && s->watch_epoch == watch_epoch;
}
/* Must the region be (re)validated before deciding? */
static inline int dev_region_stale(const DevRegionState* s, uint32_t map_epoch, uint32_t watch_epoch) {
    return s->state == DEV_REGION_UNKNOWN || s->map_epoch != map_epoch || s->watch_epoch != watch_epoch;
}

#endif
