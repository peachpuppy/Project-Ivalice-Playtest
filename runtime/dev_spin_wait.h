#ifndef IVALICE_DEV_SPIN_WAIT_H
#define IVALICE_DEV_SPIN_WAIT_H
/* How long the game's own "wait this many cycles" routine takes.
 *
 * The routine is a loop of two instructions that takes 4 off a counter until it
 * would fall below zero. Its caller gives the wait in ARM9 cycles. That is right
 * on the console: the subtraction costs 1 cycle and the branch back costs 3.
 * Our general clock charges 1 cycle for every instruction, so the wait was only
 * half as long as the game asked for.
 *
 * It matters where the game waits for a device. After a VBlank it waits 392
 * system ticks, the time the 3D engine needs to exchange its two lists, and then
 * asks once whether the engine is ready. With half the wait the answer was "no",
 * and a scene drawn in 3D on both screens never changed screens.
 *
 * Pure arithmetic, no game state. Used by dev_spin_wait_hook.inc and tested by
 * tests/dev_spin_wait_test.c. */
#include <stdint.h>

/* One pass of the loop: what it takes off the counter, and what it costs. */
#define DEV_SPIN_WAIT_COUNT_PER_PASS 4u
#define DEV_SPIN_WAIT_CYCLES_PER_PASS 4u

/* How many passes that branch back may run in one step, starting at cycle `now`.
 *
 * `remaining` is the loop's counter. The last pass, which leaves the loop, is
 * never counted: the game's own instructions run it and set the flags.
 * A step ends with the first pass that reaches `bound`, the next moment at which
 * anything else could happen. At least one pass runs if the loop has one left. */
static inline uint32_t dev_spin_wait_passes(uint32_t remaining, uint64_t now, uint64_t bound) {
    const uint32_t passes_left = remaining / DEV_SPIN_WAIT_COUNT_PER_PASS;

    if (passes_left == 0) {
        return 0;
    }
    if (bound <= now) {
        return 1;
    }

    const uint64_t cycles_to_bound = bound - now;
    const uint64_t passes_to_bound =
        cycles_to_bound / DEV_SPIN_WAIT_CYCLES_PER_PASS +
        (cycles_to_bound % DEV_SPIN_WAIT_CYCLES_PER_PASS != 0);
    return passes_to_bound < passes_left ? (uint32_t)passes_to_bound : passes_left;
}

#endif
