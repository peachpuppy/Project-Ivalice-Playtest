/* Authored test for the region-block code-write watch (runtime/dev_block_watch.h).
 * No game data. Checks marking and hits, shared lines, the region state rules,
 * and a randomized soundness model of the runtime's use: a region that still
 * counts as runnable always has exactly the bytes it had when it was validated. */
#include "dev_block_watch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static DevBlockWatch watch;
static uint8_t host[96 * 1024];
static uint64_t rng = 0x243f6a8885a308d3ull;
static unsigned next_random(unsigned n) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)(rng % n); }

static void basic_cases(uint8_t* B) {
    memset(&watch, 0, sizeof(watch));
    CHECK(dev_block_watch_hit(&watch, B, B + 3) == 0);
    dev_block_watch_mark(&watch, B + 100, B + 103, 7);           /* region 7 watches bytes 100..103 */
    CHECK(dev_block_watch_hit(&watch, B + 100, B + 100) == 8);
    CHECK(dev_block_watch_hit(&watch, B + 103, B + 106) == 8);    /* overlaps the last watched byte */
    CHECK(dev_block_watch_hit(&watch, B + 96, B + 99) == 0);      /* same line, data next to code: no hit */
    CHECK(dev_block_watch_hit(&watch, B + 104, B + 107) == 0);
    CHECK(dev_block_watch_hit(&watch, B + 64, B + 67) == 0);
    CHECK(dev_block_watch_hit(&watch, B + 128, B + 131) == 0);    /* next line: untouched */
    CHECK(dev_block_watch_hit(&watch, B + 126, B + 129) == 0);    /* across the boundary, no watched byte */
    dev_block_watch_mark(&watch, B + 100, B + 100, 7);            /* re-marking by the same region */
    CHECK(dev_block_watch_hit(&watch, B + 100, B + 100) == 8);
    dev_block_watch_mark(&watch, B + 120, B + 121, 3);            /* another region on the same line */
    CHECK(dev_block_watch_hit(&watch, B + 100, B + 100) == DEV_BLOCK_WATCH_MULTI);
    CHECK(dev_block_watch_hit(&watch, B + 110, B + 113) == 0);    /* between them: still no hit */
    dev_block_watch_mark(&watch, B + 200, B + 400, 0);            /* chunk over several lines, region 0 */
    for (unsigned off = 200; off <= 400; off += 8) CHECK(dev_block_watch_hit(&watch, B + off, B + off) == 1);
    CHECK(dev_block_watch_hit(&watch, B + 196, B + 199) == 0);    /* just before the chunk */
    CHECK(dev_block_watch_hit(&watch, B + 197, B + 200) == 1);    /* one byte into it */
    CHECK(dev_block_watch_hit(&watch, B + 401, B + 404) == 0);    /* just after the chunk */
    CHECK(dev_block_watch_hit(&watch, B + 448, B + 451) == 0);
    /* Watched bytes of two regions on two lines: a write over both is shared. */
    dev_block_watch_mark(&watch, B + 1084, B + 1087, 4);          /* end of a line */
    dev_block_watch_mark(&watch, B + 1088, B + 1089, 5);          /* start of the next */
    CHECK(dev_block_watch_hit(&watch, B + 1086, B + 1089) == DEV_BLOCK_WATCH_MULTI);
    CHECK(dev_block_watch_hit(&watch, B + 1084, B + 1085) == 5);
    CHECK(dev_block_watch_hit(&watch, B + 1089, B + 1092) == 6);
    CHECK(dev_block_watch_bits(0, 63) == ~(uint64_t)0 && dev_block_watch_bits(3, 3) == 8u && dev_block_watch_bits(62, 63) == (uint64_t)3 << 62);
    /* A line that hashes to a watched line's slot: ignored while only the other
     * line is watched (the slot's tag); once both are watched the slot answers for
     * either line with the union of their byte masks (only more conservative). */
    const uint8_t* alias = (const uint8_t*)((uintptr_t)(B + 2048) + ((uintptr_t)DEV_BLOCK_WATCH_SLOTS << DEV_BLOCK_WATCH_SHIFT));
    CHECK(dev_block_watch_slot(alias) == dev_block_watch_slot(B + 2048));
    dev_block_watch_mark(&watch, B + 2048, B + 2051, 9);
    CHECK(dev_block_watch_hit(&watch, B + 2048, B + 2048) == 10);
    CHECK(dev_block_watch_hit(&watch, alias, alias + 3) == 0);         /* other line, same slot: no hit */
    CHECK(dev_block_watch_hit(&watch, alias + 62, alias + 65) == 0);   /* other lines on both slots */
    dev_block_watch_mark(&watch, alias, alias, 9);                     /* now both lines watched */
    CHECK(dev_block_watch_hit(&watch, alias, alias) == 10 && dev_block_watch_hit(&watch, B + 2048, B + 2048) == 10);
    CHECK(dev_block_watch_hit(&watch, alias + 3, alias + 3) == 10);    /* shared slot: union of the masks */
    CHECK(dev_block_watch_hit(&watch, alias + 4, alias + 7) == 0);     /* no watched byte at these offsets */
    /* Region state rules. */
    DevRegionState s = {0, 0, 0};
    CHECK(dev_region_stale(&s, 0, 0) && !dev_region_runnable(&s, 0, 0));
    s.state = DEV_REGION_VALID; s.map_epoch = 3; s.watch_epoch = 9;
    CHECK(!dev_region_stale(&s, 3, 9) && dev_region_runnable(&s, 3, 9));
    CHECK(dev_region_stale(&s, 4, 9) && !dev_region_runnable(&s, 4, 9));   /* mapping changed */
    CHECK(dev_region_stale(&s, 3, 10) && !dev_region_runnable(&s, 3, 10)); /* shared line written */
    s.state = DEV_REGION_FAILED;
    CHECK(!dev_region_stale(&s, 3, 9) && !dev_region_runnable(&s, 3, 9));  /* failed stays failed until a change */
}

/* The runtime's protocol, on a 64 KiB "guest memory": regions watch 1-4 byte
 * ranges; validation snapshots and marks; each guest write goes through the hit
 * rules (one region -> unknown, shared -> epoch bump); mapping changes bump the
 * map epoch. Soundness: runnable => bytes unchanged since validation. */
enum { REGIONS = 48, RANGES = 4 };
static size_t start[REGIONS][RANGES], len[REGIONS][RANGES];
static unsigned nranges[REGIONS];
static uint8_t saved[REGIONS][RANGES][96];
static DevRegionState state[REGIONS];
static uint32_t map_epoch, watch_epoch;

static void validate(uint8_t* B, unsigned r) {
    for (unsigned k = 0; k < nranges[r]; ++k) {
        memcpy(saved[r][k], B + start[r][k], len[r][k]);
        dev_block_watch_mark(&watch, B + start[r][k], B + start[r][k] + len[r][k] - 1, r);
    }
    state[r].state = DEV_REGION_VALID; state[r].map_epoch = map_epoch; state[r].watch_epoch = watch_epoch;
}

/* far: 0 for one 64 KiB area; otherwise a second area at B + far whose lines hash
 * to the same watch slots as the first (far = SLOTS << SHIFT), so every address
 * has a colliding twin. */
static size_t far_offset;
static size_t place(size_t at) { return (far_offset && next_random(2)) ? at + far_offset : at; }
static void model(uint8_t* B, size_t size) {
    memset(&watch, 0, sizeof(watch));
    memset(state, 0, sizeof(state));
    map_epoch = watch_epoch = 0;
    for (unsigned r = 0; r < REGIONS; ++r) {
        nranges[r] = 1 + next_random(RANGES);
        const size_t base = place(next_random((unsigned)(size - 4096)));
        for (unsigned k = 0; k < nranges[r]; ++k) {
            len[r][k] = 2 + next_random(95);
            start[r][k] = base + next_random(4000 - 96);
        }
    }
    unsigned long long runnable = 0, hits = 0, epochs = 0;
    for (unsigned round = 0; round < 2000000; ++round) {
        const unsigned op = next_random(100), r = next_random(REGIONS);
        if (op < 70) {                                   /* guest write of 1, 2 or 4 bytes */
            const size_t n = (size_t)1 << next_random(3), at = place(next_random((unsigned)(size - n)));
            for (size_t b = 0; b < n; ++b) B[at + b] = (uint8_t)next_random(256);
            const uint32_t hit = dev_block_watch_hit(&watch, B + at, B + at + n - 1);
            if (hit == DEV_BLOCK_WATCH_MULTI) { ++watch_epoch; ++epochs; }
            else if (hit) { state[hit - 1].state = DEV_REGION_UNKNOWN; ++hits; }
        } else if (op < 71) {
            ++map_epoch;                                 /* CP15 / WRAMCNT change */
        } else if (dev_region_stale(&state[r], map_epoch, watch_epoch)) {
            validate(B, r);
        } else if (dev_region_runnable(&state[r], map_epoch, watch_epoch)) {
            ++runnable;
            for (unsigned k = 0; k < nranges[r]; ++k) CHECK(!memcmp(saved[r][k], B + start[r][k], len[r][k]));
        }
    }
    CHECK(runnable > 10000 && hits > 1000);
    fprintf(stderr, "watch model runnable=%llu hits=%llu epochs=%llu\n", runnable, hits, epochs);
}

int main(void) {
    uint8_t* const B = host + ((4096u - ((uintptr_t)host & 4095u)) & 4095u);   /* page-aligned base */
    basic_cases(B);
    model(B, 64 * 1024);
    /* Colliding lines: a second area exactly one watch-table span away. */
    far_offset = (size_t)DEV_BLOCK_WATCH_SLOTS << DEV_BLOCK_WATCH_SHIFT;
    uint8_t* big = (uint8_t*)calloc(far_offset + 64 * 1024 + 4096, 1);
    CHECK(big != NULL);
    if (big) { model(big + ((4096u - ((uintptr_t)big & 4095u)) & 4095u), 64 * 1024); free(big); }
    printf("dev_block_watch checks=%llu failures=%llu\n", checks, failures);
    return failures ? 1 : 0;
}
