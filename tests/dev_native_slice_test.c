/* Authored test for the native slice scheduler policy (runtime/dev_native_slice.h).
 * No game data. Checks the option parser, the reference CPU choice rule, the
 * video edge and budget arithmetic, and a two-CPU model of the slice loop:
 *   - the CPUs never drift apart by more than one slice plus one instruction;
 *   - no continuation turn starts at or past a device edge that a full device
 *     advance has not yet processed (edges are processed only at slice starts);
 *   - a frame start is always the first turn of a slice. */
#include "dev_native_slice.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned long long checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void parse_cases(void) {
    unsigned t = 99;
    CHECK(dev_native_slice_parse(NULL, &t) && t == 0);
    CHECK(dev_native_slice_parse("", &t) && t == 0);
    CHECK(dev_native_slice_parse("0", &t) && t == 0);
    CHECK(dev_native_slice_parse("off", &t) && t == 0);
    CHECK(dev_native_slice_parse("64", &t) && t == 64);
    CHECK(dev_native_slice_parse("1", &t) && t == 1);
    CHECK(dev_native_slice_parse("65536", &t) && t == 65536);
    CHECK(!dev_native_slice_parse("65537", &t) && t == 0);
    CHECK(!dev_native_slice_parse("99999999999999999999", &t));
    CHECK(!dev_native_slice_parse("-1", &t));
    CHECK(!dev_native_slice_parse("64k", &t));
    CHECK(!dev_native_slice_parse(" 64", &t));
    CHECK(!dev_native_slice_parse("00", &t));
}

static void choose_cases(void) {
    /* Same rule as dev_boot_run: lower system clock runs; tie -> ARM9 unless odd. */
    CHECK(dev_native_slice_choose(0, 0) == 0);
    CHECK(dev_native_slice_choose(1, 0) == 1);
    CHECK(dev_native_slice_choose(2, 1) == 0);
    CHECK(dev_native_slice_choose(3, 1) == 1);
    CHECK(dev_native_slice_choose(10, 6) == 0);
    CHECK(dev_native_slice_choose(14, 6) == 1);
    for (uint64_t a = 0; a < 200; ++a)
        for (uint64_t b = 0; b < 100; ++b) {
            const uint64_t arm9 = a / 2;
            const unsigned want = arm9 < b ? 0u : arm9 > b ? 1u : (a & 1u) ? 1u : 0u;
            CHECK(dev_native_slice_choose(a, b) == want);
        }
}

static void edge_cases(void) {
    const uint64_t L = DEV_NATIVE_SLICE_LINE;
    CHECK(dev_native_slice_video_edge(0) == 1584);
    CHECK(dev_native_slice_video_edge(1583) == 1584);
    CHECK(dev_native_slice_video_edge(1584) == L);
    CHECK(dev_native_slice_video_edge(L - 1) == L);
    CHECK(dev_native_slice_video_edge(L) == L + 1584);
    CHECK(dev_native_slice_video_edge(191 * L + 5) == 191 * L + 1584);
    CHECK(dev_native_slice_video_edge(192 * L) == 193 * L);         /* VBlank lines: no latch */
    CHECK(dev_native_slice_video_edge(262 * L + 100) == 263 * L);   /* next frame's line 0 */
    CHECK(dev_native_slice_video_edge(263 * L) == 263 * L + 1584);
    CHECK(dev_native_slice_video_edge(UINT64_MAX) == UINT64_MAX);
    for (uint64_t t = 0; t < 3 * 263 * L; t += 7) {
        const uint64_t e = dev_native_slice_video_edge(t);
        CHECK(e > t && e - t <= L);
    }
    CHECK(dev_native_slice_budget(10, 64) == 74);
    CHECK(dev_native_slice_budget(UINT64_MAX - 10, 64) == UINT64_MAX);
    CHECK(dev_native_slice_more(5, 10, 11, 12, 13));
    CHECK(!dev_native_slice_more(10, 10, 11, 12, 13));
    CHECK(!dev_native_slice_more(5, 10, 5, 12, 13));
    CHECK(!dev_native_slice_more(5, 10, 11, 5, 13));
    CHECK(!dev_native_slice_more(5, 10, 11, 12, 5));
}

/* Two-CPU model of slice_run in ivalice_dev_boot.c. Each "instruction" costs
 * 1..4 ARM9 cycles or 1..3 ARM7 cycles. Devices own edges every 701 ticks
 * (raster-like, derived from the last advance) and a frame every 263 lines. */
static uint64_t rng = 0x9e3779b97f4a7c15ull;
static unsigned next_random(unsigned n) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (unsigned)(rng % n); }

static void model(unsigned slice) {
    uint64_t cycles[2] = {0, 0}, device_time = 0, device_edge = 701, frames = 0;
    const uint64_t frame_ticks = (uint64_t)DEV_NATIVE_SLICE_LINE * DEV_NATIVE_SLICE_LINES;
    uint64_t max_gap = 0;
    unsigned long long slices = 0, continued = 0;
    while (cycles[1] < 40ull * frame_ticks) {
        const unsigned cpu = dev_native_slice_choose(cycles[0], cycles[1]);
        const uint64_t start = cpu ? cycles[1] : cycles[0] / 2;
        const uint64_t budget = dev_native_slice_budget(start, slice);
        const uint64_t video = dev_native_slice_video_edge(start);
        const uint64_t frame_before = frames;
        ++slices;
        /* First turn: full device advance at this CPU's clock (monotonic max). */
        if (start > device_time) {
            device_time = start;
            while (device_time >= device_edge) device_edge += 701;
            frames = device_time / frame_ticks;
        }
        for (unsigned turn = 0;; ++turn) {
            const uint64_t now = cpu ? cycles[1] : cycles[0] / 2;
            if (turn) {
                /* A continuation turn must not start past an unprocessed edge. */
                CHECK(now < device_edge || device_time > now);
                CHECK(now < video);
                CHECK(now < budget);
            }
            cycles[cpu] += cpu ? 1u + next_random(3) : 1u + next_random(4);
            const uint64_t after = cpu ? cycles[1] : cycles[0] / 2;
            if (frames != frame_before) break;           /* host loop handles the frame */
            if (!dev_native_slice_more(after, budget, UINT64_MAX, device_edge, video)) break;
            ++continued;
        }
        const uint64_t a = cycles[0] / 2, b = cycles[1], gap = a > b ? a - b : b - a;
        if (gap > max_gap) max_gap = gap;
    }
    /* Drift bound: one slice plus one instruction (4 ARM9 cycles = 2 ticks). */
    CHECK(max_gap <= slice + 3u);
    CHECK(continued > 0 || slice == 1);
    fprintf(stderr, "model slice=%u slices=%llu continued=%llu max_gap=%llu\n", slice, slices, continued,
            (unsigned long long)max_gap);
}

static void halt_cases(void) {
    unsigned on = 9;
    CHECK(dev_native_slice_parse_halt(NULL, &on) && on == 0);
    CHECK(dev_native_slice_parse_halt("off", &on) && on == 0);
    CHECK(dev_native_slice_parse_halt("jump", &on) && on == 1);
    CHECK(dev_native_slice_parse_halt("1", &on) && on == 1);
    CHECK(!dev_native_slice_parse_halt("64", &on) && on == 0);
    const uint64_t M = UINT64_MAX;
    /* Earliest bound wins; result is relative to now. */
    CHECK(dev_native_slice_halt_hop(1000, 5000, 1606, M, M, 4096, NULL) == 606);
    CHECK(dev_native_slice_halt_hop(1000, 1200, 1606, M, M, 4096, NULL) == 200);
    CHECK(dev_native_slice_halt_hop(1000, M, 1606, 1064, M, 4096, NULL) == 64);
    CHECK(dev_native_slice_halt_hop(1000, M, 1606, M, 1064, 4096, NULL) == 64);
    CHECK(dev_native_slice_halt_hop(1000, M, M, M, M, 4096, NULL) == 4096);
    /* A bound already reached still makes progress. */
    CHECK(dev_native_slice_halt_hop(1000, 900, 1606, M, M, 4096, NULL) == 1);
    CHECK(dev_native_slice_halt_hop(1000, 1000, 1606, M, M, 4096, NULL) == 1);
    unsigned which = 99;
    dev_native_slice_halt_hop(1000, 5000, 1606, M, M, 4096, &which); CHECK(which == 1);
    dev_native_slice_halt_hop(1000, 1200, 1606, M, M, 4096, &which); CHECK(which == 0);
    dev_native_slice_halt_hop(1000, M, 1606, 1064, M, 4096, &which); CHECK(which == 2);
    dev_native_slice_halt_hop(1000, M, 1606, M, 1064, 4096, &which); CHECK(which == 3);
    dev_native_slice_halt_hop(1000, M, M, M, M, 4096, &which); CHECK(which == 4);
    dev_native_slice_halt_hop(1000, 900, 1606, M, M, 4096, &which); CHECK(which == 5);
    /* Never past any bound (when the bound is ahead) and never zero. */
    for (uint64_t now = 0; now < 20000; now += 37) {
        const uint64_t timer = now + 1 + (now * 7) % 3000, raster = now + 1 + (now * 13) % 1700;
        const uint64_t other = now + (now * 3) % 200, busy = (now & 1) ? now + 64 : M;
        const uint64_t hop = dev_native_slice_halt_hop(now, timer, raster, other, busy, 4096, NULL);
        CHECK(hop >= 1 && hop <= 4096);
        CHECK(now + hop <= timer && now + hop <= raster && now + hop <= busy);
        CHECK(other <= now ? hop == 1 : now + hop <= other);
    }
}

static void yield_cases(void) {
    unsigned f = 9;
    CHECK(dev_native_slice_parse_yield(NULL, &f) && f == 0);
    CHECK(dev_native_slice_parse_yield("off", &f) && f == 0);
    CHECK(dev_native_slice_parse_yield("ipc", &f) && f == DEV_NATIVE_SLICE_YIELD_IPC);
    CHECK(dev_native_slice_parse_yield("spin", &f) && f == DEV_NATIVE_SLICE_YIELD_SPIN);
    CHECK(dev_native_slice_parse_yield("ipc,spin", &f) && f == (DEV_NATIVE_SLICE_YIELD_IPC | DEV_NATIVE_SLICE_YIELD_SPIN));
    CHECK(dev_native_slice_parse_yield("spin,ipc", &f) && f == (DEV_NATIVE_SLICE_YIELD_IPC | DEV_NATIVE_SLICE_YIELD_SPIN));
    CHECK(!dev_native_slice_parse_yield("ipc,", &f) && f == 0);
    CHECK(!dev_native_slice_parse_yield("ipcx", &f) && f == 0);
    CHECK(!dev_native_slice_parse_yield("1", &f) && f == 0);
    CHECK(dev_native_slice_ipc_address(0x04000180u));
    CHECK(dev_native_slice_ipc_address(0x04000184u));
    CHECK(dev_native_slice_ipc_address(0x04000188u));
    CHECK(dev_native_slice_ipc_address(0x0400018Bu));
    CHECK(!dev_native_slice_ipc_address(0x0400018Cu));
    CHECK(!dev_native_slice_ipc_address(0x0400017Fu));
    CHECK(dev_native_slice_ipc_address(0x04100000u));
    CHECK(!dev_native_slice_ipc_address(0x04100004u));
    CHECK(!dev_native_slice_ipc_address(0x04000208u));   /* IME is not IPC */
    CHECK(!dev_native_slice_ipc_address(0x041000FFu));

    DevNativeSliceSpin s;
    unsigned long long step = 0, writes = 0;
    /* A 3-instruction polling loop (load, test, branch back) with no writes:
     * reported once the head has been reached 4 times. */
    dev_native_slice_spin_reset(&s, writes, step);
    int spun = 0;
    unsigned at = 0;
    for (unsigned i = 0; i < 30 && !spun; ++i) {
        static const uint32_t loop[3] = {0x0201016Cu, 0x02010170u, 0x02010174u};
        spun = dev_native_slice_spin_step(&s, loop[i % 3], writes, ++step, 4);
        at = i;
    }
    CHECK(spun && at == 9);    /* head marked at i = 0, reached again at 3, 6, 9 */
    /* The same boundary seen twice (block stop, then slice check) counts once. */
    dev_native_slice_spin_reset(&s, writes, step);
    spun = 0;
    for (unsigned i = 0; i < 60; ++i) {
        static const uint32_t loop[2] = {0x02000100u, 0x02000104u};
        const uint32_t pc = loop[(i / 2) % 2];
        if (!(i & 1)) ++step;               /* every boundary reported twice */
        spun |= dev_native_slice_spin_step(&s, pc, writes, step, 1000);
    }
    CHECK(!spun && s.hits <= 16);
    /* A copy loop writes every iteration: never a spin. */
    dev_native_slice_spin_reset(&s, writes, step);
    spun = 0;
    for (unsigned i = 0; i < 300; ++i) {
        static const uint32_t loop[3] = {0x020093E0u, 0x020093E4u, 0x020093E8u};
        if (i % 3 == 1) ++writes;
        spun |= dev_native_slice_spin_step(&s, loop[i % 3], writes, ++step, 4);
    }
    CHECK(!spun);
    /* Straight-line code: never a spin. */
    dev_native_slice_spin_reset(&s, writes, step);
    spun = 0;
    for (uint32_t pc = 0x02000000u; pc < 0x02001000u; pc += 4)
        spun |= dev_native_slice_spin_step(&s, pc, writes, ++step, 4);
    CHECK(!spun);
}

/* Write generations. Host memory is a buffer of 64 pages; each cached entry
 * watches 1-3 random ranges; random writes go through the bump. Soundness: an
 * entry that still validates has exactly the bytes it had when it was filled. */
static uint8_t host[64 * 4096];
static DevNativeGenTable gtable;
static void gen_cases(void) {
    uint8_t* const B = host + ((4096u - ((uintptr_t)host & 4095u)) & 4095u);   /* page-aligned base */
    const size_t HOST = 63u * 4096u;
    unsigned mode = 9;
    CHECK(dev_native_gen_parse(NULL, &mode) && mode == 0);
    CHECK(dev_native_gen_parse("off", &mode) && mode == 0);
    CHECK(dev_native_gen_parse("1", &mode) && mode == 1);
    CHECK(dev_native_gen_parse("check", &mode) && mode == 2);
    CHECK(!dev_native_gen_parse("yes", &mode) && mode == 0);

    DevNativeGenEntry e;
    const uint8_t* p = B + 4096 * 10 + 100;
    dev_native_gen_begin(&e, 0x02000000u, 0, 7);
    CHECK(!dev_native_gen_valid(&e, &gtable, 0x02000000u, 0, 7));      /* not yet selected */
    CHECK(dev_native_gen_add(&e, &gtable, p, p + 3));
    e.selected = &e;
    CHECK(dev_native_gen_valid(&e, &gtable, 0x02000000u, 0, 7));
    CHECK(!dev_native_gen_valid(&e, &gtable, 0x02000004u, 0, 7));      /* other address */
    CHECK(!dev_native_gen_valid(&e, &gtable, 0x02000000u, 1, 7));      /* other mode */
    CHECK(!dev_native_gen_valid(&e, &gtable, 0x02000000u, 0, 8));      /* mapping changed */
    dev_native_gen_bump(&gtable, B + 4096 * 30, B + 4096 * 30 + 3);
    CHECK(dev_native_gen_valid(&e, &gtable, 0x02000000u, 0, 7));       /* unrelated page */
    dev_native_gen_bump(&gtable, p + 2000, p + 2000);
    CHECK(!dev_native_gen_valid(&e, &gtable, 0x02000000u, 0, 7));      /* same page, other bytes: conservative */
    /* A chunk across a host page boundary watches both pages. */
    const uint8_t* edge = B + 4096 * 20 - 2;
    dev_native_gen_begin(&e, 0x02000100u, 1, 7);
    CHECK(dev_native_gen_add(&e, &gtable, edge, edge + 3) && e.count == 2);
    e.selected = &e;
    dev_native_gen_bump(&gtable, edge + 3, edge + 3);
    CHECK(!dev_native_gen_valid(&e, &gtable, 0x02000100u, 1, 7));
    /* Pages sharing a counter only invalidate more often. */
    const uint8_t* alias = (const uint8_t*)((uintptr_t)p + (uintptr_t)DEV_NATIVE_GEN_SLOTS * 4096u);
    CHECK(dev_native_gen_slot(alias) == dev_native_gen_slot(p));
    /* No room for a ninth page. */
    dev_native_gen_begin(&e, 0, 0, 0);
    for (unsigned i = 0; i < DEV_NATIVE_GEN_PAGES; ++i) CHECK(dev_native_gen_add(&e, &gtable, B + 4096 * (2 * i), B + 4096 * (2 * i)));
    CHECK(!dev_native_gen_add(&e, &gtable, B + 4096 * 40, B + 4096 * 40));
    CHECK(dev_native_gen_add(&e, &gtable, B + 4096 * 2, B + 4096 * 2));   /* already watched */
    CHECK(dev_native_gen_index(0x02000000u, 16384) < 16384);

    /* Randomized soundness model. */
    enum { ENTRIES = 64, MAXR = 3 };
    static DevNativeGenEntry cache[ENTRIES];
    static size_t start[ENTRIES][MAXR], len[ENTRIES][MAXR];
    static unsigned ranges[ENTRIES];
    static uint8_t saved[ENTRIES][MAXR][64];
    unsigned long long hits = 0, refills = 0;
    for (unsigned i = 0; i < HOST; ++i) B[i] = (uint8_t)i;
    for (unsigned round = 0; round < 400000; ++round) {
        const unsigned op = next_random(4), k = next_random(ENTRIES);
        if (op == 0) {   /* guest write of 1, 2 or 4 bytes anywhere */
            const size_t at = next_random((unsigned)(HOST - 4)), n = (size_t)1 << next_random(3);
            for (size_t b = 0; b < n; ++b) B[at + b] = (uint8_t)next_random(256);
            dev_native_gen_bump(&gtable, B + at, B + at + n - 1);
        } else if (op == 1 || !cache[k].selected) {   /* (re)fill entry k */
            dev_native_gen_begin(&cache[k], k, 0, 1);
            ranges[k] = 1 + next_random(MAXR);
            int ok = 1;
            for (unsigned r = 0; r < ranges[k]; ++r) {
                len[k][r] = 1 + next_random(64);
                start[k][r] = next_random((unsigned)(HOST - len[k][r]));
                memcpy(saved[k][r], B + start[k][r], len[k][r]);
                /* One host chunk per guest page, as gen_add_range does. */
                size_t s = start[k][r], end = s + len[k][r];
                while (ok && s < end) {
                    size_t chunk = 4096 - (s & 4095);
                    if (chunk > end - s) chunk = end - s;
                    ok = dev_native_gen_add(&cache[k], &gtable, B + s, B + s + chunk - 1);
                    s += chunk;
                }
            }
            cache[k].selected = ok ? &cache[k] : NULL;
            ++refills;
        } else if (dev_native_gen_valid(&cache[k], &gtable, k, 0, 1)) {
            ++hits;
            for (unsigned r = 0; r < ranges[k]; ++r) CHECK(!memcmp(saved[k][r], B + start[k][r], len[k][r]));
        }
    }
    CHECK(hits > 1000);
    fprintf(stderr, "gen model hits=%llu refills=%llu\n", hits, refills);
}

int main(void) {
    parse_cases();
    gen_cases();
    halt_cases();
    yield_cases();
    choose_cases();
    edge_cases();
    model(1);
    model(16);
    model(64);
    model(256);
    model(2048);
    printf("dev_native_slice checks=%llu failures=%llu\n", checks, failures);
    return failures ? 1 : 0;
}
