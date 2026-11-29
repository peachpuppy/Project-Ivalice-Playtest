/* difftest_sandbox.c - isolated guest memory for one differential test run.
 *
 * Bytes come from, in order: what this run wrote; the read-only image (code,
 * literal pools, constant tables); otherwise a value derived from the case
 * seed and the byte address. The derived value is stable, so reading the same
 * unwritten address twice gives the same answer, like real RAM. The I/O window
 * 0x04000000-0x04FFFFFF is volatile instead: every read returns a fresh seeded
 * value and writes are logged but not stored, so status-polling loops end.
 * Both executors see exactly the same rules because they share this file.
 */
#include "difftest.h"

#include <stdlib.h>
#include <string.h>

#define DT_INDEX_SIZE 4096u

typedef struct DtIndex { uint16_t slot[DT_INDEX_SIZE]; } DtIndex;
static DtIndex g_index_store[2];
static DtSandbox* g_index_owner[2];

uint64_t dt_mix(uint64_t x) {
    x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull;
    x ^= x >> 27; x *= 0x94d049bb133111ebull;
    x ^= x >> 31;
    return x;
}

static DtIndex* index_of(DtSandbox* s) {
    for (unsigned i = 0; i < 2; ++i) if (g_index_owner[i] == s) return &g_index_store[i];
    for (unsigned i = 0; i < 2; ++i)
        if (!g_index_owner[i]) { g_index_owner[i] = s; return &g_index_store[i]; }
    abort();
}

void dt_sandbox_reset(DtSandbox* s, uint64_t seed, const uint8_t* image, uint32_t base, uint32_t size) {
    if (!s->pages) {
        s->pages = (DtPage*)calloc(DT_MAX_PAGES, sizeof(DtPage));
        if (!s->pages) abort();
    }
    memset(index_of(s), 0, sizeof(DtIndex));
    s->seed = seed;
    s->image = image; s->image_base = base; s->image_size = size;
    s->page_count = 0; s->overflow = 0; s->io_reads = 0;
    s->hash = 0xcbf29ce484222325ull; s->events = 0;
    s->calls = 0; s->unaligned = 0;
    s->code_start = s->code_end = 0; s->code_written = 0;
}

static DtPage* page_find(DtSandbox* s, uint32_t addr, int create) {
    DtIndex* ix = index_of(s);
    const uint32_t key = (addr >> 12) + 1u;
    uint32_t h = (key * 2654435761u) & (DT_INDEX_SIZE - 1u);
    for (;;) {
        const uint16_t slot = ix->slot[h];
        if (!slot) break;
        if (s->pages[slot - 1u].key == key) return &s->pages[slot - 1u];
        h = (h + 1u) & (DT_INDEX_SIZE - 1u);
    }
    if (!create) return NULL;
    if (s->page_count >= DT_MAX_PAGES) { s->overflow = 1; return NULL; }
    DtPage* p = &s->pages[s->page_count];
    memset(p->written, 0, sizeof p->written);
    p->key = key;
    ix->slot[h] = (uint16_t)(++s->page_count);
    return p;
}

static int is_io(uint32_t addr) { return (addr >> 24) == 0x04u; }

static const DtSegment* g_segments;
static unsigned g_segment_count;

void dt_sandbox_set_segments(const DtSegment* segments, unsigned count) {
    g_segments = segments;
    g_segment_count = count;
}

static uint8_t byte_at(DtSandbox* s, uint32_t addr) {
    const DtPage* p = page_find(s, addr, 0);
    if (p && p->written[addr & 4095u]) return p->data[addr & 4095u];
    if (s->image && addr - s->image_base < s->image_size) return s->image[addr - s->image_base];
    for (unsigned i = 0; i < g_segment_count; ++i)
        if (addr - g_segments[i].base < g_segments[i].size) return g_segments[i].data[addr - g_segments[i].base];
    return (uint8_t)(dt_seeded_word(s, addr & ~3u) >> (8u * (addr & 3u)));
}

/* Unwritten memory is seeded one aligned word at a time, so that structure
 * fields look like real data: about 40% aligned heap pointers (so code that
 * follows pointers keeps making aligned accesses), 30% small numbers and 30%
 * arbitrary bits. */
uint32_t dt_seeded_word(const DtSandbox* s, uint32_t aligned) {
    const uint64_t h = dt_mix(s->seed ^ ((uint64_t)aligned * 0x9e3779b97f4a7c15ull));
    const uint32_t pick = (uint32_t)(h % 10u), v = (uint32_t)(h >> 32);
    if (pick < 4u) return DT_HEAP_BASE + (v % 0x4000u) * 4u;
    if (pick < 7u) return v % 256u;
    return v;
}

static void log_event(DtSandbox* s, const DtEvent* e) {
    const uint32_t* w = (const uint32_t*)e;
    for (unsigned i = 0; i < sizeof(DtEvent) / 4u; ++i) {
        s->hash ^= w[i];
        s->hash *= 0x100000001b3ull;
    }
    if (s->events < DT_EVENT_KEEP) s->keep[s->events] = *e;
    ++s->events;
}

uint32_t dt_fetch(DtSandbox* s, uint32_t addr, unsigned size) {
    uint32_t v = 0;
    for (unsigned i = 0; i < size; ++i) v |= (uint32_t)byte_at(s, addr + i) << (8u * i);
    return v;
}

uint32_t dt_read(DtSandbox* s, uint32_t addr, unsigned size) {
    uint32_t v;
    if (is_io(addr)) {
        v = (uint32_t)dt_mix(s->seed ^ 0x10ull ^ ((uint64_t)addr << 20) ^ ((uint64_t)s->io_reads++ << 52));
        if (size < 4) v &= (1u << (8u * size)) - 1u;
    } else {
        v = dt_fetch(s, addr, size);
    }
    DtEvent e;
    memset(&e, 0, sizeof e);
    e.kind = DT_EV_READ; e.size = size; e.addr = addr; e.value = v;
    log_event(s, &e);
    return v;
}

void dt_write(DtSandbox* s, uint32_t addr, uint32_t value, unsigned size) {
    if (size < 4) value &= (1u << (8u * size)) - 1u;
    DtEvent e;
    memset(&e, 0, sizeof e);
    e.kind = DT_EV_WRITE; e.size = size; e.addr = addr; e.value = value;
    log_event(s, &e);
    if (addr + size > s->code_start && addr < s->code_end) s->code_written = 1;
    if (is_io(addr)) return;
    for (unsigned i = 0; i < size; ++i) {
        DtPage* p = page_find(s, addr + i, 1);
        if (!p) return;
        p->data[(addr + i) & 4095u] = (uint8_t)(value >> (8u * i));
        p->written[(addr + i) & 4095u] = 1;
    }
}

uint32_t dt_stub_call(DtSandbox* s, DtEventKind kind, uint32_t target, const uint32_t r[16]) {
    DtEvent e;
    memset(&e, 0, sizeof e);
    e.kind = kind; e.addr = target;
    for (unsigned i = 0; i < 4; ++i) e.r[i] = r[i];
    e.sp = r[13]; e.lr = r[14];
    log_event(s, &e);
    return (uint32_t)dt_mix(s->seed ^ 0xca11ull ^ ((uint64_t)(s->calls++) << 32));
}
