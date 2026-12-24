/* The game's "wait this many cycles" routine, charged as on the console.
 *
 * Runtime side of dev_spin_wait.h, which tells why. Included once by
 * ivalice_dev_boot.c: run_one_body calls it when the ARM9 stands at the loop, and
 * dev_region_blocks.inc hands the loop back to run_one_body.
 *
 * IVALICE_DEV_SPIN_WAIT=off    gives the short waits of older builds (to compare).
 * IVALICE_DEV_SCREEN_SWAP_TRACE=1    writes a line each time the game asks the 3D
 *                                    engine whether it may change screens. */

/* The loop: `subs r0,r0,#4` and `bcs` back to it. Found in the game's main program;
 * eight places call it. */
#define SPIN_WAIT_LOOP 0x02008B9Cu
#define SPIN_WAIT_WORDS 2u
static const uint32_t spin_wait_code[SPIN_WAIT_WORDS] = {0xE2500004u, 0x2AFFFFFDu};

/* In the game's VBlank routine 0x020F94F8, which gives the 3D picture to the other
 * screen: the instruction that reads the 3D engine's status register. */
#define SCREEN_SWAP_STATUS_READ 0x020F9528u
/* How many times that routine has changed screens in the running scene. */
#define SCREEN_SWAP_COUNTER 0x02131BCCu

/* The 3D engine's status register (GXSTAT) and its "still working" bit. */
#define GEOMETRY_STATUS 0x04000600u
#define GEOMETRY_IS_BUSY (1u << 27)

#define TICKS_PER_LINE 2130u
#define LINES_PER_PICTURE 263u
#define FIRST_VBLANK_LINE 192u

static unsigned spin_wait_exact;
static unsigned screen_swap_trace;
static unsigned long long spin_wait_steps, spin_wait_passes;

static int is_spin_wait_loop(uint32_t pc, unsigned thumb) {
    return spin_wait_exact && !thumb && pc == SPIN_WAIT_LOOP;
}

static int is_traced_screen_swap(uint32_t pc, unsigned thumb) {
    return screen_swap_trace && !thumb && pc == SCREEN_SWAP_STATUS_READ;
}

/* The ARM9 cycle at which something else may need its turn. */
static uint64_t spin_wait_bound(void) {
    const int must_look_after_each_pass = !slice_live || slice_yield_flags || dma.running_channels;
    if (must_look_after_each_pass) {
        return cycles[0];
    }

    /* Inside a slice: exactly where slice_more() would end it. */
    uint64_t tick = slice_budget;
    if (timer_deadline[0] < tick) tick = timer_deadline[0];
    if (raster.next_irq_edge < tick) tick = raster.next_irq_edge;
    if (slice_video_edge < tick) tick = slice_video_edge;
    return tick > UINT64_MAX / 2u ? UINT64_MAX : tick * 2u;
}

/* Runs passes of the loop. Returns 0 when the game's own instructions must run. */
static int spin_wait_turn(void) {
    if (!npc_words(SPIN_WAIT_LOOP, spin_wait_code, SPIN_WAIT_WORDS)) {
        return 0;
    }

    const uint32_t passes = dev_spin_wait_passes(g_cpu.R[0], cycles[0], spin_wait_bound());
    if (!passes) {
        return 0;
    }

    const uint64_t cost = (uint64_t)passes * DEV_SPIN_WAIT_CYCLES_PER_PASS;
    require(cost <= UINT64_MAX - cycles[0], "CPU cycle clock overflow");
    g_cpu.R[0] -= passes * DEV_SPIN_WAIT_COUNT_PER_PASS;
    cycles[0] += cost;
    contexts[0] = g_cpu;
    ++spin_wait_steps;
    spin_wait_passes += passes;
    return 1;
}

/* Changes nothing: the read that follows brings the video clock to this moment too. */
static void trace_screen_swap(void) {
    const uint64_t now = cycles[0] / 2u;
    const uint64_t picture_ticks = (uint64_t)TICKS_PER_LINE * LINES_PER_PICTURE;
    const uint64_t vblank_start = (uint64_t)TICKS_PER_LINE * FIRST_VBLANK_LINE;
    const uint64_t ticks_after_vblank = (now % picture_ticks + picture_ticks - vblank_start) % picture_ticks;

    dev_video_time(now);
    const int is_engine_ready = !(dev_geometry_read(GEOMETRY_STATUS, 4) & GEOMETRY_IS_BUSY);
    fprintf(stderr, "DEV_SCREEN_SWAP picture=%llu ticks_after_vblank=%llu engine_ready=%d swaps=%u\n",
            (unsigned long long)dev_video_frames(), (unsigned long long)ticks_after_vblank,
            is_engine_ready, (unsigned)read_bus(SCREEN_SWAP_COUNTER, 4));
}

static void spin_wait_report(void) {
    fprintf(stderr, "DEV_SPIN_WAIT exact=%u steps=%llu passes=%llu\n",
            spin_wait_exact, spin_wait_steps, spin_wait_passes);
}

static void spin_wait_init(void) {
    const char* wait_option = getenv("IVALICE_DEV_SPIN_WAIT");
    const char* trace_option = getenv("IVALICE_DEV_SCREEN_SWAP_TRACE");
    const int is_off = wait_option && !strcmp(wait_option, "off");
    require(!wait_option || !*wait_option || is_off, "IVALICE_DEV_SPIN_WAIT must be off");

    spin_wait_exact = !is_off;
    screen_swap_trace = trace_option && !strcmp(trace_option, "1");
    spin_wait_steps = 0;
    spin_wait_passes = 0;

    static int is_report_registered;
    if (!is_report_registered) {
        is_report_registered = 1;
        atexit(spin_wait_report);
    }
}
