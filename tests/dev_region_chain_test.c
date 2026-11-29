/* Authored test for region-to-region chaining (runtime/dev_region_chain.h). No game
 * data. Checks:
 * 1. dev_chain_decide against a model of the ordinary scheduler (slice_run's loop,
 *    then run_one_body's turn start, selection and rb_enter), for every combination
 *    of the facts: it continues exactly when that turn would only enter a validated
 *    region and the boundary has no exit request.
 * 2. The leave-target memo: after any sequence of fills, a probe answers only for
 *    the exact (pc, thumb) it remembered, and always with the search's answer.
 * 3. A toy machine run twice, with the ordinary turn after every region leave and
 *    with a trampoline that chains through dev_chain_decide: the same instruction
 *    trace, IRQ entries, hooks, validations and final state, fewer scheduler turns.
 * Every loop is bounded (fixed seeds and step limits). */
#include "dev_region_chain.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; if (failures < 20) fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static unsigned next_random(unsigned n) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)(rng % n); }

/* ---- 1. decision vs. the ordinary next turn ---- */
enum { T_SLICE_END, T_DMA, T_HALT, T_GX, T_FAIL, T_IRQ_RETURN_STOP, T_IRQ, T_HOOK, T_ROW, T_REFUSE_OR_VALIDATE, T_ENTER };
/* What the scheduler does after the leave, in its own order. */
static unsigned ordinary_turn(const DevChainFacts* f, unsigned dma, unsigned halt) {
    if (f->frame_changed || f->slice_over) return T_SLICE_END;          /* slice_run loop (stop/halt cases below) */
    if (halt) return T_SLICE_END;                                       /* slice_run: halted ends the slice */
    if (dma) return T_DMA;                                              /* run_one_body: DMA turn */
    if (f->geometry_stalled) return T_GX;
    if (f->mode_invalid) return T_FAIL;
    if (f->special_pc) return T_IRQ_RETURN_STOP;
    if (f->irq_pending) return T_IRQ;
    if (f->hook) return T_HOOK;                                         /* may act (superset) */
    if (f->no_row) return T_ROW;                                        /* per-instruction function */
    if (f->not_runnable) return T_REFUSE_OR_VALIDATE;                   /* rb_enter validates or refuses */
    return T_ENTER;
}
static void decision_cases(void) {
    for (unsigned bits = 0; bits < (1u << 13); ++bits) {
        DevChainFacts f;
        unsigned b = bits;
        f.exit_request = b & 1u; b >>= 1;
        f.frame_changed = b & 1u; b >>= 1;
        f.slice_over = b & 1u; b >>= 1;
        const unsigned dma = b & 1u; b >>= 1;
        const unsigned halt = b & 1u; b >>= 1;
        f.dma_halt_done = (unsigned char)(dma | halt);
        f.geometry_stalled = b & 1u; b >>= 1;
        f.mode_invalid = b & 1u; b >>= 1;
        f.special_pc = b & 1u; b >>= 1;
        f.irq_pending = b & 1u; b >>= 1;
        f.hook = b & 1u; b >>= 1;
        f.no_row = b & 1u; b >>= 1;
        f.not_runnable = (unsigned char)((b & 1u) | f.no_row); /* no row: nothing to run */
        const unsigned why = dev_chain_decide(&f);
        const unsigned turn = ordinary_turn(&f, dma, halt);
        CHECK((why == DEV_CHAIN_GO) == (turn == T_ENTER && !f.exit_request));
        CHECK(why < DEV_CHAIN_REASONS);
        if (why != DEV_CHAIN_GO) {
            /* The reason names a fact that is set, and no earlier one is. */
            const unsigned char v[] = {f.exit_request, f.frame_changed, f.slice_over, f.dma_halt_done, f.geometry_stalled,
                                       f.mode_invalid, f.special_pc, f.irq_pending, f.hook, f.no_row, f.not_runnable};
            CHECK(v[why - 1u]);
            for (unsigned k = 0; k + 1u < why; ++k) CHECK(!v[k]);
        }
        /* Lean facts (the five slice/device facts 0): dev_chain_lean_go is the GO answer. */
        if (!f.frame_changed && !f.slice_over && !f.dma_halt_done && !f.mode_invalid && !f.irq_pending)
            CHECK(dev_chain_lean_go(f.exit_request, f.geometry_stalled, f.special_pc, f.hook, !f.no_row, !f.not_runnable) ==
                  (why == DEV_CHAIN_GO));
    }
}

/* ---- 2. leave-target memo ---- */
typedef struct Row { uint32_t pc; unsigned thumb; } Row;
static Row rows[3000];
static unsigned row_count;
static int row_cmp(const void* a, const void* b) {
    const Row* x = (const Row*)a; const Row* y = (const Row*)b;
    if (x->pc != y->pc) return x->pc < y->pc ? -1 : 1;
    return (int)x->thumb - (int)y->thumb;
}
static uint32_t search(uint32_t pc, unsigned thumb) { /* block_row's answer: row + 1, or 0 */
    unsigned lo = 0, hi = row_count;
    while (lo < hi) { const unsigned mid = lo + (hi - lo) / 2u;
        if (rows[mid].pc < pc || (rows[mid].pc == pc && rows[mid].thumb < thumb)) lo = mid + 1u; else hi = mid; }
    return lo < row_count && rows[lo].pc == pc && rows[lo].thumb == thumb ? lo + 1u : 0u;
}
static DevChainCache cache;
static void memo_cases(void) {
    for (unsigned round = 0; round < 8; ++round) {
        row_count = 0;
        const uint32_t base = 0x02000000u + 0x10000u * round;
        while (row_count < sizeof(rows) / sizeof(rows[0])) {
            const unsigned thumb = next_random(2);
            Row r = {base + (next_random(0x4000u) << (thumb ? 1 : 2)), thumb};
            int dup = 0;
            for (unsigned k = 0; k < row_count && !dup; ++k) dup = rows[k].pc == r.pc && rows[k].thumb == r.thumb;
            if (!dup) rows[row_count++] = r;
        }
        qsort(rows, row_count, sizeof(rows[0]), row_cmp);
        memset(&cache, 0, sizeof(cache));
        unsigned hits = 0;
        for (unsigned q = 0; q < 200000u; ++q) {
            uint32_t pc; unsigned thumb;
            const unsigned kind = next_random(4);
            if (kind < 2) { const Row* r = &rows[next_random(row_count)]; pc = r->pc; thumb = kind ? r->thumb : r->thumb ^ 1u; }
            else if (kind == 2) { pc = base + 2u * next_random(0x8000u); thumb = next_random(2); }
            else { pc = (uint32_t)next_random(0xFFFFFFFFu) & ~1u; thumb = next_random(2); }
            uint32_t row1 = 0xDEADu;
            if (dev_chain_probe(&cache, pc, thumb, &row1)) { ++hits; CHECK(row1 == search(pc, thumb)); }
            else dev_chain_fill(&cache, pc, thumb, search(pc, thumb));
            /* The same question now always hits with the search's answer. */
            row1 = 0xDEADu;
            CHECK(dev_chain_probe(&cache, pc, thumb, &row1) && row1 == search(pc, thumb));
        }
        CHECK(hits > 1000u);
    }
    /* Two keys in one slot: only the remembered one answers; a row of 0 is "no row". */
    memset(&cache, 0, sizeof(cache));
    uint32_t a = 0x02000000u, b = a + 4u, row1 = 0;
    while (dev_chain_slot(b, 0) != dev_chain_slot(a, 0)) b += 4u;
    dev_chain_fill(&cache, a, 0, 7u);
    CHECK(dev_chain_probe(&cache, a, 0, &row1) && row1 == 7u);
    CHECK(!dev_chain_probe(&cache, b, 0, &row1));
    CHECK(!dev_chain_probe(&cache, a, 1, &row1) || dev_chain_slot(a, 1) != dev_chain_slot(a, 0));
    dev_chain_fill(&cache, b, 0, 0u);
    CHECK(dev_chain_probe(&cache, b, 0, &row1) && row1 == 0u);
    CHECK(!dev_chain_probe(&cache, a, 0, &row1));
    CHECK(!dev_chain_probe(&cache, 0u, 0, &row1) || dev_chain_slot(0u, 0) == dev_chain_slot(b, 0));
}

/* ---- 2b. the runtime's memo (DevChainSet, slow frames 2) ----
 * Model of rb_chain_memo / rb_validate: a lookup that misses fills a slot with the search's
 * answer, a hook flag and the row's current selection record; a "validation" of a row changes
 * its record and rewrites the slot that holds that row. After every operation every
 * remembered slot must equal the full answers. */
static DevChainSet sets[1u << DEV_CHAIN_SET_BITS_MAX];
static unsigned memo_bits = DEV_CHAIN_SET_BITS; /* speed-964: IVALICE_DEV_CHAIN_MEMO_BITS */
static uintptr_t record[3001]; /* per row + 1: the selection record (rb_selected) */
static unsigned hook_of(uint32_t pc, unsigned thumb) { return ((pc >> 3) ^ thumb) % 7u == 0u; }
static void fake_fn(void) {}
static const DevChainSlot* memo_lookup(uint32_t pc, unsigned thumb, unsigned* fills) {
    DevChainSlot* m = dev_chain_find_n(sets, memo_bits, pc, thumb);
    if (m) return m;
    ++*fills;
    const uint32_t row1 = search(pc, thumb);
    m = dev_chain_insert_n(sets, memo_bits, pc, thumb);
    m->row1 = row1;
    if (row1) { m->region = row1 / 5u; m->fn = fake_fn; m->sel = (const void*)record[row1]; }
    if (hook_of(pc, thumb)) m->key |= 4u;
    return m;
}
static void memo_slot_ok(const DevChainSlot* m, uint32_t pc, unsigned thumb) {
    const uint32_t row1 = search(pc, thumb);
    CHECK(dev_chain_slot_is(m, pc, thumb));
    CHECK(m->row1 == row1);
    CHECK(dev_chain_slot_hook(m) == hook_of(pc, thumb));
    if (row1) CHECK(m->region == row1 / 5u && m->fn == fake_fn && m->sel == (const void*)record[row1]);
    else CHECK(!m->region && !m->fn && !m->sel);
}
static void memo2_cases(void) {
    CHECK(sizeof(void*) != 8 || (sizeof(DevChainSlot) == 32u && sizeof(DevChainSet) == 64u));
    static const unsigned bits_cases[] = {DEV_CHAIN_SET_BITS, DEV_CHAIN_SET_BITS_MIN, DEV_CHAIN_SET_BITS_MAX};
    for (unsigned round = 0; round < 9; ++round) {
        memo_bits = bits_cases[round / 3u];
        row_count = 0;
        const uint32_t base = 0x02000000u + 0x10000u * round;
        while (row_count < sizeof(rows) / sizeof(rows[0])) {
            const unsigned thumb = next_random(2);
            Row r = {base + (next_random(0x4000u) << (thumb ? 1 : 2)), thumb};
            int dup = 0;
            for (unsigned k = 0; k < row_count && !dup; ++k) dup = rows[k].pc == r.pc && rows[k].thumb == r.thumb;
            if (!dup) rows[row_count++] = r;
        }
        qsort(rows, row_count, sizeof(rows[0]), row_cmp);
        memset(sets, 0, sizeof(sets));
        for (unsigned i = 0; i <= row_count; ++i) record[i] = next_random(2) ? 0u : 0x1000u + 16u * i;
        unsigned fills = 0, lookups = 0, validations = 0;
        for (unsigned q = 0; q < 200000u; ++q) {
            const unsigned kind = next_random(8);
            if (kind == 0) { /* rb_validate of one row: new record, the slot that holds the row follows */
                const unsigned i = next_random(row_count);
                record[i + 1u] = next_random(3) ? 0x200000u + 16u * (q & 0xFFFFu) : 0u;
                DevChainSlot* m = dev_chain_find_n(sets, memo_bits, rows[i].pc, rows[i].thumb);
                if (m && m->row1 == i + 1u) m->sel = (const void*)record[i + 1u];
                ++validations;
                continue;
            }
            uint32_t pc; unsigned thumb;
            if (kind < 5) { const Row* r = &rows[next_random(row_count)]; pc = r->pc; thumb = r->thumb; }
            else if (kind == 5) { const Row* r = &rows[next_random(row_count)]; pc = r->pc; thumb = r->thumb ^ 1u; }
            else if (kind == 6) { pc = base + 2u * next_random(0x8000u); thumb = next_random(2); }
            else { pc = (uint32_t)next_random(0xFFFFFFFFu) & ~1u; thumb = next_random(2); }
            const DevChainSlot* m = memo_lookup(pc, thumb, &fills);
            ++lookups;
            memo_slot_ok(m, pc, thumb);
            /* Every slot of a few random sets still tells the truth about its own PC. */
            const DevChainSet* s = &sets[next_random(1u << memo_bits)];
            for (unsigned w = 0; w < 2; ++w)
                if (s->way[w].key) memo_slot_ok(&s->way[w], s->way[w].pc, (s->way[w].key >> 1) & 1u);
        }
        CHECK((memo_bits < DEV_CHAIN_SET_BITS || fills + 20000u < lookups) && validations > 1000u); /* many hits (at the default size or larger), many validations */
    }
    memo_bits = DEV_CHAIN_SET_BITS;
    CHECK(dev_chain_set_of(0x02001234u, 1u) == dev_chain_set_of_n(0x02001234u, 1u, DEV_CHAIN_SET_BITS));
    /* Two ways: two PCs of one set are both kept; a third forgets the older fill. */
    memset(sets, 0, sizeof(sets));
    uint32_t a = 0x02000000u, b = a + 4u, c;
    while (dev_chain_set_of(b, 0) != dev_chain_set_of(a, 0)) b += 4u;
    c = b + 4u;
    while (dev_chain_set_of(c, 0) != dev_chain_set_of(a, 0)) c += 4u;
    dev_chain_insert(sets, a, 0)->row1 = 1u;
    CHECK(dev_chain_find(sets, a, 0) && !dev_chain_find(sets, b, 0) && !dev_chain_find(sets, a, 1));
    dev_chain_insert(sets, b, 0)->row1 = 2u;
    CHECK(dev_chain_find(sets, a, 0) && dev_chain_find(sets, a, 0)->row1 == 1u);
    CHECK(dev_chain_find(sets, b, 0) && dev_chain_find(sets, b, 0)->row1 == 2u);
    dev_chain_insert(sets, c, 0)->row1 = 3u;
    CHECK(!dev_chain_find(sets, a, 0));
    CHECK(dev_chain_find(sets, b, 0) && dev_chain_find(sets, b, 0)->row1 == 2u);
    CHECK(dev_chain_find(sets, c, 0) && dev_chain_find(sets, c, 0)->row1 == 3u);
    /* An empty slot never answers, not even for PC 0 in ARM mode. */
    memset(sets, 0, sizeof(sets));
    CHECK(!dev_chain_find(sets, 0u, 0) && !dev_chain_find(sets, 0u, 1));
}

/* ---- 3. toy machine: ordinary turns vs. chaining ---- */
#define TOY_PCS 96u
#define TOY_REGIONS 32u
typedef struct Toy {
    /* program */
    unsigned next[TOY_PCS], alt[TOY_PCS], hook[TOY_PCS];
    int region_of[TOY_PCS];
    unsigned fails[TOY_REGIONS], regions, budget;
    /* state */
    unsigned pc, pending, exit_request, running;
    unsigned long long step, frame, slice_steps, turns, chains, irqs, hooks, validations;
    unsigned state[TOY_REGIONS]; /* 0 unknown, 1 valid, 2 failed */
    uint64_t trace;
} Toy;
static void toy_exec(Toy* t) {
    t->trace = (t->trace ^ (t->pc + 1u)) * 0x100000001b3ull;
    ++t->step; ++t->slice_steps;
    t->pc = (t->step % 3u) ? t->next[t->pc] : t->alt[t->pc];
    if (!(t->step % 37u)) t->pending = 1;                    /* an IRQ is raised by a device write */
    if (!(t->step % 101u)) ++t->frame;                       /* video time reaches a frame end */
    if (!(t->step % 29u)) {                                  /* a guest write hits a region's code bytes */
        const unsigned r = (unsigned)(t->step / 29u) % t->regions;
        t->state[r] = 0;
        if (t->running == r + 1u) t->exit_request = 1;
    }
    if (!(t->step % 101u) || !(t->step % 37u)) t->exit_request = 1; /* those came through MMIO */
}
/* The region boundary's PC-independent checks (like the lean fast path, which does
 * not look at a target outside the region: rows of the region are checked below). */
static int toy_boundary(const Toy* t, unsigned long long frame0) {
    return !t->exit_request && t->frame == frame0 && t->slice_steps < t->budget && !t->pending;
}
static void toy_run(Toy* t, int chain, unsigned long long limit) {
    while (t->step < limit) {
        const unsigned long long frame0 = t->frame;            /* slice start */
        t->slice_steps = 0;
        for (;;) {
            ++t->turns;
            /* run_one_body */
            if (t->pending) { t->pending = 0; ++t->irqs; t->trace = (t->trace ^ 0x1111u) * 0x100000001b3ull; }
            else if (t->hook[t->pc]) { ++t->hooks; t->trace ^= 0x2222u; toy_exec(t); }
            else {
                int r = t->region_of[t->pc];
                if (r >= 0 && t->state[r] == 0) { ++t->validations; t->state[r] = t->fails[r] ? 2u : 1u; }
                if (r < 0 || t->state[r] != 1) toy_exec(t);
                else {
                    t->running = (unsigned)r + 1u; t->exit_request = 0;
                    for (;;) {
                        toy_exec(t);
                        if (!toy_boundary(t, frame0)) break;                   /* stop: the turn ends */
                        if (t->region_of[t->pc] == r) { if (t->hook[t->pc]) break; continue; } /* next row */
                        if (!chain) break;                                     /* leave: the turn ends */
                        DevChainFacts f;
                        memset(&f, 0, sizeof(f));
                        f.exit_request = (unsigned char)t->exit_request;
                        f.frame_changed = t->frame != frame0;
                        f.slice_over = t->slice_steps >= t->budget || t->step >= limit; /* the loop's bounds */
                        f.irq_pending = (unsigned char)t->pending;
                        f.hook = (unsigned char)t->hook[t->pc];
                        f.no_row = t->region_of[t->pc] < 0;
                        f.not_runnable = f.no_row || t->state[t->region_of[t->pc]] != 1;
                        if (dev_chain_decide(&f) != DEV_CHAIN_GO) break;
                        r = t->region_of[t->pc]; t->running = (unsigned)r + 1u; t->exit_request = 0; ++t->chains;
                    }
                    t->running = 0;
                }
            }
            /* slice_run loop */
            if (t->frame != frame0 || t->slice_steps >= t->budget || t->step >= limit) break;
        }
    }
}
static void toy_program(Toy* t) {
    memset(t, 0, sizeof(*t));
    t->budget = 8u + next_random(40u);
    unsigned pc = 0, r = 0;
    while (pc < TOY_PCS) {
        const unsigned len = 1u + next_random(8u), in_region = next_random(4u) != 0 && r < TOY_REGIONS;
        for (unsigned k = 0; k < len && pc < TOY_PCS; ++k, ++pc) t->region_of[pc] = in_region ? (int)r : -1;
        if (in_region) { t->fails[r] = next_random(8u) == 0; ++r; }
    }
    t->regions = r ? r : 1u;
    for (unsigned i = 0; i < TOY_PCS; ++i) {
        t->next[i] = next_random(3u) ? (i + 1u) % TOY_PCS : next_random(TOY_PCS); /* fall through or call/return */
        t->alt[i] = next_random(TOY_PCS);
        t->hook[i] = next_random(16u) == 0;
    }
}
static void toy_cases(void) {
    unsigned long long chained = 0, saved = 0;
    for (unsigned n = 0; n < 300u; ++n) {
        static Toy a, b;
        toy_program(&a);
        b = a;
        toy_run(&a, 0, 20000u);
        toy_run(&b, 1, 20000u);
        CHECK(a.trace == b.trace && a.step == b.step && a.pc == b.pc && a.frame == b.frame);
        CHECK(a.irqs == b.irqs && a.hooks == b.hooks && a.validations == b.validations && a.pending == b.pending);
        CHECK(!memcmp(a.state, b.state, sizeof(a.state)));
        CHECK(a.chains == 0 && b.turns + b.chains == a.turns);
        chained += b.chains; saved += a.turns - b.turns;
    }
    CHECK(chained > 10000u && saved == chained);
}

int main(void) {
    decision_cases();
    memo_cases();
    memo2_cases();
    toy_cases();
    printf("dev_region_chain_test checks=%llu failures=%llu\n", checks, failures);
    return failures ? 1 : 0;
}
