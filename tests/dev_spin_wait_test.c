/* The game's "wait this many cycles" loop takes as long as the game asks for, however
 * it is cut into steps. Authored numbers only, no game data. */
#include "dev_spin_wait.h"

#include <stdio.h>

static unsigned failures;

static void check(int is_true, const char* what) {
    if (!is_true) {
        ++failures;
        fprintf(stderr, "FAIL %s\n", what);
    }
}

/* Runs a whole wait whose steps may be at most `step_cycles` long; returns its length. */
static uint64_t run_wait(uint32_t counter, uint64_t start, uint64_t step_cycles) {
    uint64_t now = start;
    for (;;) {
        const uint32_t passes = dev_spin_wait_passes(counter, now, now + step_cycles);
        if (!passes) {
            return now - start;
        }
        counter -= passes * DEV_SPIN_WAIT_COUNT_PER_PASS;
        now += (uint64_t)passes * DEV_SPIN_WAIT_CYCLES_PER_PASS;
    }
}

static void test_wait_outlasts_the_exchange_of_the_3d_lists(void) {
    /* What the game asks for before it changes screens, and how long our 3D engine is
     * busy after a VBlank (GPU3D.cpp: CycleCount after the swap command). */
    const uint32_t asked_arm9_cycles = 0x310;
    const uint64_t engine_busy_ticks = 325;
    const uint64_t waited_ticks = run_wait(asked_arm9_cycles, 1000, 256) / 2;

    check(waited_ticks == 392, "the wait takes the 392 ticks that the game asks for");
    check(waited_ticks > engine_busy_ticks, "the 3D engine is ready after the wait");
}

static void test_length_does_not_depend_on_the_steps(void) {
    for (uint64_t step_cycles = 0; step_cycles < 40; ++step_cycles) {
        check(run_wait(0x310, 7, step_cycles) == 0x310, "a wait cut into steps keeps its length");
    }
    check(run_wait(0x310, 7, UINT64_MAX / 2) == 0x310, "a wait in one step keeps its length");
}

static void test_a_step_ends_at_its_bound(void) {
    check(dev_spin_wait_passes(400, 100, 108) == 2, "two passes reach a bound 8 cycles away");
    check(dev_spin_wait_passes(400, 100, 109) == 3, "a pass that starts before the bound still runs");
    check(dev_spin_wait_passes(400, 100, 100) == 1, "at the bound one pass runs, then the others get a turn");
    check(dev_spin_wait_passes(400, 100, 50) == 1, "past the bound one pass runs");
    check(dev_spin_wait_passes(400, 100, UINT64_MAX) == 100, "without a bound the whole wait is one step");
}

static void test_the_last_pass_is_left_to_the_game(void) {
    check(dev_spin_wait_passes(0, 100, 200) == 0, "an empty counter leaves the loop");
    check(dev_spin_wait_passes(3, 100, 200) == 0, "less than one pass leaves the loop");
    check(dev_spin_wait_passes(4, 100, 200) == 1, "exactly one pass still branches back");
}

int main(void) {
    test_wait_outlasts_the_exchange_of_the_3d_lists();
    test_length_does_not_depend_on_the_steps();
    test_a_step_ends_at_its_bound();
    test_the_last_pass_is_left_to_the_game();
    if (failures) {
        return 1;
    }
    puts("spin wait: ok");
    return 0;
}
