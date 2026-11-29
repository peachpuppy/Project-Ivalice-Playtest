/* Authored tests (no game data) for the schedule-changing native switches
 * IVALICE_DEV_NATIVE_HALT7_SKIP and IVALICE_DEV_NATIVE_CARD_LONG (runtime/dev_native_slice.h).
 * Build: cl /W4 /WX /std:c11 /I runtime tests/dev_event_order_test.c runtime/dev_raster.c
 * 1. dev_native_slice_raster_next_irq agrees with the raster model itself (dev_raster.c):
 *    advancing to the predicted edge raises an enabled IRQ for that CPU, advancing to one
 *    tick before raises none; "no edge" means three whole frames raise none.
 * 2. dev_native_halt7_skip: the decision and the catch-up clock obey their contract.
 * 3. A small two-CPU schedule model: with the skip, the halted ARM7 still wakes exactly at
 *    its own bound events, wakes for an ARM9-raised IRQ no later than the plain schedule's
 *    one-slice bound, is never moved ahead of the ARM9, and takes fewer turns.
 * Randomized with a fixed seed and fixed iteration counts, so it always terminates. */
#include "dev_native_slice.h"
#include "dev_raster.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned long long checks, failures;
static void check(int ok, const char* what, unsigned long long a, unsigned long long b) {
    ++checks;
    if (!ok && ++failures <= 20) printf("FAIL %s (%llu, %llu)\n", what, a, b);
}
static uint64_t rng_state = 0x9e3779b97f4a7c15ull;
static uint64_t rnd(void) {
    rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17;
    return rng_state;
}
static uint64_t below(uint64_t n) { return n ? rnd() % n : 0; }

static uint32_t raster_irq_at(uint64_t from, uint16_t control, unsigned cpu, uint64_t to) {
    DevRaster r; dev_raster_reset(&r);
    r.time = from; r.control[cpu] = control; r.next_irq_edge = 0; /* force the full edge test */
    uint32_t irq[2] = {0, 0};
    if (!dev_raster_advance(&r, to, irq)) return 0xffffffffu;
    return irq[cpu];
}

static void test_raster(void) {
    const uint64_t frame = DEV_NATIVE_SLICE_FRAME, line = DEV_NATIVE_SLICE_LINE;
    unsigned long long found = 0, none = 0;
    for (unsigned i = 0; i < 400000; ++i) {
        uint64_t time;
        switch (i & 3u) {
        case 0: time = below(frame * 20u); break;
        case 1: time = below(frame * 20u) / line * line + (rnd() & 1u ? DEV_NATIVE_SLICE_ARM7_HBLANK : DEV_NATIVE_SLICE_ARM9_HBLANK) - 1u + below(3); break;
        case 2: time = (below(20) * frame + DEV_NATIVE_SLICE_VISIBLE * line) - 1u + below(3); break;
        default: time = (uint64_t)1 << 40 | below(frame * 5u); break;
        }
        const unsigned cpu = (unsigned)(rnd() & 1u);
        uint16_t control = (uint16_t)(rnd() & 0xffb8u);
        if (i % 5u == 0) control = (uint16_t)(control & 0xff7fu); /* compare line below 256 more often */
        const uint32_t ie = (uint32_t)(rnd() & 7u);
        const uint64_t e = dev_native_slice_raster_next_irq(time, control, cpu, ie);
        if (e == UINT64_MAX) {
            ++none;
            const uint32_t irq = raster_irq_at(time, control, cpu, time + 3u * frame);
            check(irq != 0xffffffffu && !(irq & ie), "no predicted edge but an enabled IRQ within 3 frames", time, control);
            continue;
        }
        ++found;
        check(e > time && e - time <= frame, "edge after time, within a frame", time, e);
        const uint32_t at = raster_irq_at(time, control, cpu, e);
        check(at != 0xffffffffu && (at & ie) != 0, "enabled IRQ at the predicted edge", time, e);
        if (e - 1u > time) {
            const uint32_t before = raster_irq_at(time, control, cpu, e - 1u);
            check(before != 0xffffffffu && !(before & ie), "no enabled IRQ before the predicted edge", time, e);
        }
    }
    printf("raster: %llu predicted edges, %llu without edge\n", found, none);
}

static void test_decision(void) {
    unsigned long long skips = 0, catches = 0;
    for (unsigned i = 0; i < 2000000; ++i) {
        DevNativeHalt7 h;
        h.arm7_now = below(1u << 20);
        h.arm9_now = h.arm7_now + below(4096) - (rnd() & 1u ? below(64) : 0);
        if (h.arm9_now > (uint64_t)1 << 40) h.arm9_now = 0;
        h.bound = rnd() % 8u == 0 ? UINT64_MAX : h.arm7_now + below(8192) - below(256);
        h.eligible = (rnd() % 8u) != 0; h.busy = (rnd() % 6u) == 0; h.irq = (rnd() % 5u) == 0;
        uint64_t to = 12345; unsigned why = 99;
        const unsigned skip = dev_native_halt7_skip(&h, &to, &why);
        check(why < DEV_HALT7_WHYS, "reason in range", why, 0);
        if (skip) {
            ++skips;
            check(h.eligible && !h.busy && !h.irq && h.arm9_now < h.bound && why == DEV_HALT7_SKIP, "skip only when nothing can wake the ARM7", i, why);
            check(to == h.arm7_now, "skip leaves the ARM7 clock", to, h.arm7_now);
            continue;
        }
        check(to >= h.arm7_now, "catch-up never moves backwards", to, h.arm7_now);
        if (!h.eligible || h.busy) { check(to == h.arm7_now, "no catch-up when not eligible or busy", to, h.arm7_now); continue; }
        const uint64_t cap = h.arm9_now < h.bound ? h.arm9_now : h.bound;
        check(to == (cap > h.arm7_now ? cap : h.arm7_now), "catch-up to min(ARM9 clock, bound)", to, cap);
        check(to <= h.arm9_now || to == h.arm7_now, "catch-up never passes the ARM9", to, h.arm9_now);
        check(to <= h.bound || to == h.arm7_now, "catch-up never passes the bound", to, h.bound);
        if (to > h.arm7_now) ++catches;
    }
    printf("decision: %llu skips, %llu catch-ups\n", skips, catches);
}

/* Two-CPU model. The ARM9 runs slices of up to `slice` ticks (ending early at raster-like
 * edges, as slice_more does). The ARM7 is halted; it has a private wake time (timer: only
 * its own turn notices it) and may get an IRQ the ARM9 raises at a random moment of a slice
 * (IPC). The plain schedule hops the ARM7 to min(own bound, ARM9 + slice); the skip schedule
 * uses halt7_turn's rule. Measures when the ARM7 wakes and how many ARM7 turns it took. */
typedef struct { uint64_t wake; unsigned turns, irq_wake; uint64_t max_ahead_after_catch; } ModelResult;
static ModelResult model(int skip, uint64_t seed, unsigned slice) {
    uint64_t saved = rng_state; rng_state = seed;
    const uint64_t timer = 2000u + below(200000), irq_at = rnd() & 1u ? 1000u + below(200000) : UINT64_MAX;
    const uint64_t edge_period = 700u + below(1500);
    uint64_t a9 = below(64), a7 = below(64);
    ModelResult r = {0, 0, 0, 0};
    int irq = 0;
    for (unsigned guard = 0; guard < 1000000u; ++guard) {
        unsigned c = a9 < a7 ? 0u : a9 > a7 ? 1u : 0u;
        if (c == 1 && skip) {
            DevNativeHalt7 h; h.arm9_now = a9; h.arm7_now = a7; h.eligible = 1; h.busy = 0; h.irq = (unsigned)irq;
            h.bound = timer; /* edges with an enabled ARM7 IRQ are part of the bound; here: the timer */
            uint64_t to = 0; unsigned why = 0;
            if (dev_native_halt7_skip(&h, &to, &why)) c = 0;
            else { a7 = to; if (a7 > a9) r.max_ahead_after_catch = a7 - a9; }
        }
        if (c == 1) {
            ++r.turns;
            if (irq || a7 >= timer) { r.wake = a7; r.irq_wake = irq && a7 < timer; break; }
            uint64_t end = timer, other = a9 + slice;
            if (other < end) end = other;
            a7 = end > a7 ? end : a7 + 1u;
        } else {
            const uint64_t next_edge = (a9 / edge_period + 1u) * edge_period;
            uint64_t end = a9 + slice;
            if (next_edge < end) end = next_edge;
            if (!irq && irq_at >= a9 && irq_at < end) irq = 1; /* raised during this ARM9 slice */
            a9 = end;
        }
    }
    rng_state = saved;
    r.wake = r.wake ? r.wake : UINT64_MAX;
    return r;
}
static void test_model(void) {
    unsigned long long plain_turns = 0, skip_turns = 0, irq_wakes = 0, timer_wakes = 0;
    for (unsigned i = 0; i < 20000; ++i) {
        const uint64_t seed = rnd() | 1u;
        const unsigned slice = (unsigned)(rnd() & 1u ? 64u : 8u + below(249));
        /* Recompute the scenario's event times exactly as model() draws them. */
        uint64_t saved = rng_state; rng_state = seed;
        const uint64_t timer = 2000u + below(200000), irq_at = rnd() & 1u ? 1000u + below(200000) : UINT64_MAX;
        rng_state = saved;
        const ModelResult p = model(0, seed, slice), s = model(1, seed, slice);
        check(p.wake != UINT64_MAX && s.wake != UINT64_MAX, "both schedules wake the ARM7", p.wake, s.wake);
        check(s.max_ahead_after_catch == 0, "catch-up never puts the ARM7 ahead of the ARM9", s.max_ahead_after_catch, 0);
        check(s.turns <= p.turns, "the skip takes no more ARM7 turns", s.turns, p.turns);
        plain_turns += p.turns; skip_turns += s.turns;
        if (!s.irq_wake) {
            ++timer_wakes;
            check(s.wake == timer, "timer wake exactly at the bound with the skip", s.wake, timer);
            check(p.irq_wake || p.wake == timer, "timer wake exactly at the bound without it", p.wake, timer);
        } else {
            ++irq_wakes;
            check(irq_at < timer && s.wake >= irq_at && s.wake <= irq_at + 2u * (uint64_t)slice, "IRQ wake within one ARM9 slice after it was raised", s.wake, irq_at);
            check(s.wake <= timer, "IRQ wake not after the timer bound", s.wake, timer);
        }
    }
    printf("model: ARM7 turns plain %llu, skip %llu; %llu timer wakes, %llu IRQ wakes\n", plain_turns, skip_turns, timer_wakes, irq_wakes);
}

int main(void) {
    unsigned on = 9;
    check(dev_native_slice_parse_onoff(NULL, &on) && on == 0, "unset is off", on, 0);
    check(dev_native_slice_parse_onoff("off", &on) && on == 0, "off", on, 0);
    check(dev_native_slice_parse_onoff("1", &on) && on == 1, "1", on, 1);
    check(!dev_native_slice_parse_onoff("2", &on) && on == 0, "2 refused", on, 0);
    check(dev_native_slice_periodic_next(0, 10, 5) == 5 && dev_native_slice_periodic_next(5, 10, 5) == 15 &&
          dev_native_slice_periodic_next(14, 10, 5) == 15 && dev_native_slice_periodic_next(UINT64_MAX - 1u, 10, 5) == UINT64_MAX,
          "periodic next", 0, 0);
    test_raster();
    test_decision();
    test_model();
    printf("DEV_EVENT_ORDER_TEST checks=%llu failures=%llu\n", checks, failures);
    return failures ? 1 : 0;
}
