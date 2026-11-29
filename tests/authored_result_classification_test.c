/* Synthetic translated instructions only; neither successor is executable. */
#include "result_classification.h"
#include "ivalice_native_schedule.h"
#include "ivalice_native_checked_bus.h"
#include "runtime_arm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fixtures/result-classification-v1/oracle.inc"
#include "classification_accounting.inc"

extern unsigned authored_cpu0_static(void), authored_cpu1_static(void);
extern const NdsDispatchEntry g_dispatch_authored_cpu0[];
extern const unsigned g_dispatch_authored_cpu0_len;

typedef struct ClassificationFixture {
    IvnWorld world;
    IvnEventJournal journal;
    IvnArmBridge bridge;
    IvnResultClassificationProfile profile;
    IvnRegion region;
    IvnMap maps[4];
    IvnTarget targets[6];
    IvnArmSite sites[4];
    IvnArmEdge edges[3];
    IvnEvent history[512];
    uint8_t bytes[4096], state[4096], permissions[4096];
} ClassificationFixture;

static ClassificationFixture fixture, saved;
static unsigned positives, rejects, assertions, dispatches;
static uint64_t run_cycle_seed, run_cycle_delta;
static void check_at(int yes, unsigned line)
{
    ++assertions;
    if (!yes) { fprintf(stderr, "CLASSIFICATION_MISMATCH line=%u\n", line); exit(2); }
}
#define check(x) check_at((x), __LINE__)
#define ok(x) check((x) == IVN_OK)
static void unexpected_reject(const char *reason)
{
    fprintf(stderr, "UNEXPECTED_CLASSIFICATION_REJECT %s\n", reason); exit(86);
}
static void put_word(unsigned offset, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) fixture.bytes[offset + i] = (uint8_t)(value >> (8 * i));
    memset(fixture.permissions + offset, IVN_R | IVN_X, 4);
}

static void setup(uint32_t value, unsigned flags, unsigned known, unsigned fiq,
                  unsigned quantum, unsigned first, unsigned remaining)
{
    memset(&fixture, 0, sizeof(fixture)); dispatches = 0;
    IvnWorld *w = &fixture.world;
    fixture.region = (IvnRegion){0x1000, 4096, fixture.bytes, fixture.state, fixture.permissions};
    fixture.maps[0] = (IvnMap){0, 0x1000, 0x1000, 4096, 7};
    fixture.maps[1] = (IvnMap){1, 0x6000, 0x1100, 4, 7};
    w->regions = &fixture.region; w->region_count = 1;
    w->maps = fixture.maps; w->map_count = 2;
    w->targets = fixture.targets; w->target_count = 6;
    memset(fixture.bytes, 0xa5, sizeof(fixture.bytes));
    memset(fixture.state, IVN_KNOWN, sizeof(fixture.state));
    memset(fixture.permissions, IVN_R | IVN_W, sizeof(fixture.permissions));
    put_word(0, 0xe1b06000); put_word(4, 0x1a00000d);
    put_word(8, 0xe3500000); put_word(0x40, 0xe3500000); put_word(0x100, 0x4770df03);
    fixture.state[0x500] = IVN_UNKNOWN; fixture.state[0x501] = IVN_OPAQUE;
    fixture.profile = (IvnResultClassificationProfile){1, 0x1000, 6,
        {0x1008, 0x1040}, {0xe3500000, 0xe3500000}, {NULL, NULL},
        {authored_cpu0_static, authored_cpu1_static}};
    for (unsigned i = 0; i < g_dispatch_authored_cpu0_len; ++i) {
        const NdsDispatchEntry *entry = g_dispatch_authored_cpu0 + i;
        if (!entry->thumb && entry->addr == 0x1000) fixture.profile.function[0] = entry->fn;
        if (!entry->thumb && entry->addr == 0x1004) fixture.profile.function[1] = entry->fn;
        check(entry->addr != 0x1008 && entry->addr != 0x1040);
    }
    check(fixture.profile.function[0] && fixture.profile.function[1]);
    fixture.sites[0] = (IvnArmSite){0x1000, 0xe1b06000, 1, 64, 0, IVNA_DATA, 0, fixture.profile.function[0], 0};
    fixture.sites[1] = (IvnArmSite){0x1004, 0x1a00000d, 0, 0, IVN_Z, IVNA_BRANCH, 0, fixture.profile.function[1], 0};
    fixture.sites[2] = (IvnArmSite){0x1008, 0xe3500000, 0, 0, 0, IVNA_DATA, 0, NULL, 0};
    fixture.sites[3] = (IvnArmSite){0x1040, 0xe3500000, 0, 0, 0, IVNA_DATA, 0, NULL, 0};
    fixture.edges[0] = (IvnArmEdge){0x1000, 0x1004};
    fixture.edges[1] = (IvnArmEdge){0x1004, 0x1008};
    fixture.edges[2] = (IvnArmEdge){0x1004, 0x1040};
    for (unsigned i = 0; i < 4; ++i) fixture.targets[i] = (IvnTarget){0, fixture.sites[i].pc, 0, 31};
    fixture.targets[4] = (IvnTarget){1, 0x6000, 1, 31};
    fixture.targets[5] = (IvnTarget){1, 0x6002, 1, 31};
    for (unsigned cpu = 0; cpu < 2; ++cpu) {
        IvaliceNativeCpuContext *c = w->cpu + cpu;
        c->id = cpu; c->known = cpu ? 0xe000u : 0xe001u;
        c->flags_known = cpu ? IVN_V : known << 28;
        c->cpsr = cpu ? (IVN_C | 0x3fu) : ((flags << 28) | 0x9fu | (fiq << 6));
        for (unsigned i = 0; i < 16; ++i) c->r[i] = 0xabc00000u + 0x100u * cpu + i;
        c->r[13] = cpu ? 0x8000 : 0x1800;
        c->r[14] = cpu ? 0x6003 : 0x1700;
        c->r[15] = cpu ? 0x6000 : 0x1000;
        c->banks[0] = (IvnBank){c->r[13] + 16, 0x99887766, 3, 0xdeadbeef, 0,
            cpu ? 0x7800u : 0x1700u, cpu ? 0x8800u : 0x2000u};
        c->banks[1] = (IvnBank){0xeeee0000, 0xdddd0000, 0, 0xfedcba98, 0, 0, 4};
        c->banks[2] = (IvnBank){0xcccc0000, 0xbbbb0000, 0, 0x87654321, 0, 0, 4};
        c->depth = 2; c->frame_limit = 8;
        for (unsigned i = 0; i < 8; ++i) c->frames[i] = (IvnFrame){cpu, 0x1700 + 4 * i, 31, c->r[13] + 4 * i};
        c->steps = 10 + cpu; c->step_limit = c->steps + (cpu ? 7 : 2);
        c->memory_ops = 5 + cpu; c->memory_limit = c->memory_ops;
        c->delay_used = 3; c->delay_limit = 100;
    }
    w->cpu[0].r[0] = value;
    w->cpu[1].blocked = 1; w->cpu[1].deadline = 1000; w->cpu[1].continuation = 0x6002;
    w->port_delay = (IvnPortDelaySite){1, 1, 0x6000, 1, 31, 0xdf03, 100};
    w->port_pending = (IvnPortDelayPending){1, 2, 0x8000, 0x6003, 0x3f, {{0}}};
    memcpy(w->port_pending.frames, w->cpu[1].frames, sizeof(w->port_pending.frames));
    w->ipc.known = IVALICE_IPC_KNOWN_ALL; w->ipc.event_limit = 100;
    w->now = 100; w->time_limit = 102; w->turn_limit = 52;
    w->quantum[0] = w->quantum[1] = quantum;
    w->external_quiescent = 1; w->event_limit = IVN_MAX_EVENTS;
    for (unsigned i = 0; i < IVN_MAX_EVENTS; ++i)
        w->events[i] = (IvnEvent){91, 92, 93, 94 + i, 95, 96};
    for (unsigned i = 0; i < 512; ++i)
        fixture.history[i] = (IvnEvent){IVN_IO_READ, 0, 0x1111, i, 0x2222, 99};
    fixture.journal = (IvnEventJournal){fixture.history, 512, 3};
    ok(ivn_prepare(w)); w->turns = 50; w->next_cpu = first; w->remaining = remaining;
    fixture.bridge.world = w; fixture.bridge.reject = unexpected_reject;
    fixture.bridge.bank[0] = (IvnArmBank){0, authored_cpu0_static, fixture.sites, 4, fixture.edges, 3};
    fixture.bridge.bank[1] = (IvnArmBank){1, authored_cpu1_static, NULL, 0, NULL, 0};
    fixture.bridge.cycles[0] = CLASSIFICATION_CYCLE_SEED0;
    fixture.bridge.cycles[1] = CLASSIFICATION_CYCLE_SEED1;
    fixture.bridge.compiled_instructions[0] = CLASSIFICATION_COMPILED_SEED0;
    fixture.bridge.compiled_instructions[1] = CLASSIFICATION_COMPILED_SEED1;
    fixture.bridge.path_hash[0] = (uint32_t)CLASSIFICATION_PATH_SEED0;
    fixture.bridge.path_hash[1] = (uint32_t)CLASSIFICATION_PATH_SEED1;
}

/* The fixed authored request boundary rejects BOTH successors before touching
 * even the bridge cursor. No new scheduler/general-stop API or original gate. */
static IvnResult request_site(IvnWorld *w, unsigned cpu)
{
    if (w != &fixture.world || cpu) return IVN_UNSUPPORTED;
    if (w->cpu[0].r[15] != fixture.profile.entry &&
        w->cpu[0].r[15] != fixture.profile.entry + 4u) return IVN_UNSUPPORTED;
    return ivn_arm_step(&fixture.bridge, cpu);
}

static IvnResult step(IvnWorld *w, unsigned cpu, void *unused)
{
    (void)unused;
    check(w == &fixture.world && cpu == 0 && dispatches < 2);
    check(w->cpu[0].r[15] == 0x1000u + 4u * dispatches);
    check(ivn_checked_bus_inert());
    IvnResult z = request_site(w, cpu);
    check(ivn_checked_bus_inert());
    ++dispatches;
    uint64_t delta = dispatches == 1 ? CLASSIFICATION_COPY_CYCLE_DELTA : run_cycle_delta;
    check(fixture.bridge.cycles[0] == run_cycle_seed + delta);
    check(fixture.bridge.path_hash[0] == (dispatches == 1 ? CLASSIFICATION_COPY_PATH : CLASSIFICATION_FINAL_PATH));
    check(fixture.bridge.compiled_instructions[0] == CLASSIFICATION_COMPILED_SEED0 + dispatches);
    check(fixture.bridge.cycles[1] == CLASSIFICATION_CYCLE_SEED1 &&
        fixture.bridge.path_hash[1] == CLASSIFICATION_PATH_SEED1 &&
        fixture.bridge.compiled_instructions[1] == CLASSIFICATION_COMPILED_SEED1);
    return z;
}

static void positive(unsigned row, unsigned flags, unsigned known, unsigned fiq,
                     unsigned quantum, unsigned first, unsigned remaining,
                     unsigned final_remaining, int full_history, int near_cycle_limit)
{
    setup(classification_oracle[row][0], flags, known, fiq, quantum, first, remaining);
    run_cycle_seed = near_cycle_limit ? UINT64_MAX - 3u : CLASSIFICATION_CYCLE_SEED0;
    run_cycle_delta = classification_oracle[row][2] ? CLASSIFICATION_NONZERO_CYCLE_DELTA : CLASSIFICATION_ZERO_CYCLE_DELTA;
    fixture.bridge.cycles[0] = run_cycle_seed;
    if (full_history) fixture.journal.count = fixture.journal.capacity;
    memcpy(&saved, &fixture, sizeof(saved));
    ok(ivn_result_classification_preflight(&fixture.world, &fixture.journal,
        &fixture.bridge, &fixture.profile));
    check(!memcmp(&saved, &fixture, sizeof(saved)) && dispatches == 0);
    IvnWorld expected = fixture.world;
    expected.cpu[0].r[6] = classification_oracle[row][0];
    expected.cpu[0].r[15] = fixture.profile.stop[classification_oracle[row][2]];
    expected.cpu[0].known |= 64u;
    expected.cpu[0].cpsr = (expected.cpu[0].cpsr & ~(IVN_N | IVN_Z)) | classification_oracle[row][1];
    expected.cpu[0].flags_known |= IVN_N | IVN_Z;
    expected.cpu[0].steps += 2; expected.now += 2; expected.turns += 2;
    expected.next_cpu = 0; expected.remaining = final_remaining;
    const IvnNativeStep steps[2] = {step, step};
    check(ivn_checked_bus_inert());
    check(ivn_run_counted_to_stop(&fixture.world, steps, NULL, 0, expected.cpu[0].r[15]) == IVN_DONE);
    check(dispatches == 2 && !memcmp(&expected, &fixture.world, sizeof(expected)));
    check(!memcmp(&saved.journal, &fixture.journal, sizeof(fixture.journal)));
    check(!memcmp(saved.bytes, fixture.bytes, sizeof(fixture.bytes)));
    check(!memcmp(saved.state, fixture.state, sizeof(fixture.state)));
    check(!memcmp(saved.permissions, fixture.permissions, sizeof(fixture.permissions)));
    check(!memcmp(&saved.region, &fixture.region, sizeof(fixture.region)));
    check(!memcmp(saved.history, fixture.history, sizeof(fixture.history)));
    check(!memcmp(saved.maps, fixture.maps, sizeof(fixture.maps)));
    check(!memcmp(saved.targets, fixture.targets, sizeof(fixture.targets)));
    check(!memcmp(saved.sites, fixture.sites, sizeof(fixture.sites)));
    check(!memcmp(saved.edges, fixture.edges, sizeof(fixture.edges)));
    check(!memcmp(&saved.profile, &fixture.profile, sizeof(fixture.profile)));
    check(!memcmp(saved.bridge.bank, fixture.bridge.bank, sizeof(fixture.bridge.bank)));
    check(fixture.bridge.compiled_instructions[0] == CLASSIFICATION_COMPILED_SEED0 + 2 &&
        fixture.bridge.compiled_instructions[1] == CLASSIFICATION_COMPILED_SEED1);
    check(fixture.bridge.cycles[0] == run_cycle_seed + (classification_oracle[row][2] ?
        CLASSIFICATION_NONZERO_CYCLE_DELTA : CLASSIFICATION_ZERO_CYCLE_DELTA));
    check(fixture.bridge.path_hash[0] == CLASSIFICATION_FINAL_PATH &&
        fixture.bridge.path_hash[1] == CLASSIFICATION_PATH_SEED1);
    check(fixture.bridge.cycles[1] == saved.bridge.cycles[1]);
    check(!fixture.bridge.memory_index && !fixture.bridge.call_hooks && ivn_checked_bus_inert());
    /* No successor request may touch world, accounting, bridge cursor or any
     * other fixture byte. The fixed request boundary runs before bridge entry. */
    memcpy(&saved, &fixture, sizeof(saved));
    check(request_site(&fixture.world, 0) == IVN_UNSUPPORTED);
    check(!memcmp(&saved, &fixture, sizeof(saved)));
    ++positives;
}

static void rejection_controls(void)
{
    for (unsigned fault = 0; fault < 46; ++fault) {
        setup(1, 15, 0, 0, 4, 0, 3);
        const IvnResultClassificationProfile *p = &fixture.profile;
        const IvnArmBridge *b = &fixture.bridge;
        switch (fault) {
        case 0: fixture.world.cpu[0].known &= ~1u; break;
        case 1: fixture.world.cpu[0].known &= ~0x2000u; break;
        case 2: fixture.world.cpu[0].known &= ~0x8000u; break;
        case 3: fixture.world.cpu[0].cpsr |= 32; break;
        case 4: fixture.world.cpu[0].cpsr &= ~128u; break;
        case 5: fixture.world.cpu[0].halted = 1; break;
        case 6: fixture.world.cpu[1].blocked = 0; break;
        case 7: fixture.world.port_pending.control ^= 128; break;
        case 8: fixture.world.cpu[1].deadline = 102; break;
        case 9: --fixture.world.cpu[0].step_limit; break;
        case 10: --fixture.world.time_limit; break;
        case 11: --fixture.world.turn_limit; break;
        case 12: fixture.sites[0].word ^= 1u << 20; break;
        case 13: fixture.sites[1].flags_required = IVN_C; break;
        case 14: --fixture.bridge.bank[0].edge_count; break;
        case 15: ++fixture.bridge.bank[0].edge_count; break;
        case 16: fixture.sites[2].fn = fixture.profile.function[0]; break;
        case 17: fixture.permissions[8] |= IVN_W; break;
        case 18: fixture.state[0] = IVN_UNKNOWN; break;
        case 19: fixture.sites[0].writes = 1; break;
        case 20: fixture.sites[1].kind = IVNA_CALL; break;
        case 21: fixture.world.cpu[1].frames[1].tag ^= 4; break;
        case 22: fixture.world.port_pending.depth = 1; break;
        case 23: fixture.world.ipc.master_enable[0] = 1; break;
        case 24: fixture.world.ipc.master_enable[1] = 1; break;
        case 25: fixture.profile.compiled_cpu[0] = authored_cpu1_static;
            fixture.bridge.bank[0].compiled_cpu = authored_cpu1_static; break;
        case 26: fixture.bridge.bank[0].compiled_cpu = authored_cpu1_static; break;
        case 27: fixture.bridge.compiled_instructions[0] = UINT64_MAX; break;
        case 28: fixture.profile.destination = 13; break;
        case 29: fixture.profile.stop[1] = 0x1000; break;
        case 30: fixture.profile.version = 2; break;
        case 31: fixture.profile.entry++; break;
        case 32: fixture.bytes[0x40] ^= 1; break;
        case 33: fixture.state[7] = 255; break;
        case 34: p = (const IvnResultClassificationProfile *)&fixture.world; break;
        case 35: b = (const IvnArmBridge *)&fixture.world; break;
        case 36: fixture.bridge.bank[0].sites = (const IvnArmSite *)&fixture.world; break;
        case 37: fixture.bridge.bank[0].edges = (const IvnArmEdge *)fixture.bytes; break;
        case 38: fixture.edges[2] = fixture.edges[1]; break;
        case 39: fixture.profile.function[0] = NULL; break;
        case 40: fixture.sites[3].pc = fixture.sites[2].pc; break;
        case 41: fixture.world.cpu[1].known &= ~0x2000u; break;
        case 42: fixture.journal.count = 513; break;
        case 43:
            fixture.maps[3] = fixture.maps[1];
            fixture.maps[0].size = 0x40;
            fixture.maps[1] = (IvnMap){0, 0x1040, 0x1008, 4, 7};
            fixture.maps[2] = (IvnMap){0, 0x1044, 0x1044, 0xfbcu, 7};
            fixture.world.map_count = 4; break;
        case 44: fixture.bridge.cycles[0] = UINT64_MAX - 2u; break;
        case 45: fixture.bridge.cycles[0] = UINT64_MAX - 1u; break;
        }
        memcpy(&saved, &fixture, sizeof(saved));
        IvnResult result = ivn_result_classification_preflight(&fixture.world, &fixture.journal, b, p);
        if (result == IVN_OK) fprintf(stderr, "ACCEPTED_FAULT %u\n", fault);
        check(result != IVN_OK && !dispatches);
        check(!memcmp(&saved, &fixture, sizeof(saved)));
        ++rejects;
    }
}

static void consumed_flag_control(void)
{
    setup(0, 0, 0, 0, 4, 0, 3);
    ok(ivn_result_classification_preflight(&fixture.world, &fixture.journal,
        &fixture.bridge, &fixture.profile));
    ok(ivn_arm_step(&fixture.bridge, 0));
    check(fixture.world.cpu[0].r[15] == 0x1004 && fixture.world.cpu[0].steps == 11);
    /* Deliberately corrupt only synthetic Z provenance after the copy.
     * The branch must reject before its callback; the prior copy is not rolled back. */
    fixture.world.cpu[0].flags_known &= ~IVN_Z;
    IvnWorld before = fixture.world;
    IvnArmBridge before_bridge = fixture.bridge;
    check(ivn_arm_step(&fixture.bridge, 0) == IVN_UNKNOWN_VALUE);
    check(!memcmp(&before, &fixture.world, sizeof(before)));
    check(fixture.bridge.compiled_instructions[0] == CLASSIFICATION_COMPILED_SEED0 + 1 &&
        fixture.bridge.compiled_instructions[1] == CLASSIFICATION_COMPILED_SEED1);
    check(!memcmp(before_bridge.cycles, fixture.bridge.cycles, sizeof(before_bridge.cycles)));
    check(!memcmp(before_bridge.path_hash, fixture.bridge.path_hash, sizeof(before_bridge.path_hash)));
}

int main(void)
{
    for (unsigned row = 0; row < 6; ++row)
        for (unsigned flags = 0; flags < 16; ++flags)
            for (unsigned known = 0; known < 16; ++known)
                for (unsigned fiq = 0; fiq < 2; ++fiq)
                    positive(row, flags, known, fiq, 4, 0, 3, 1, 0, 0);
    positive(0, 15, 0, 0, 4, 1, 3, 2, 0, 0);
    positive(1, 0, 15, 1, 1, 0, 0, 0, 1, 0);
    positive(3, 7, 3, 0, 2, 0, 0, 0, 0, 0);
    positive(4, 9, 4, 1, 8, 0, 7, 5, 0, 0);
    positive(0, 15, 0, 0, 4, 0, 3, 1, 0, 1);
    positive(1, 0, 15, 1, 4, 0, 3, 1, 0, 1);
    rejection_controls();
    consumed_flag_control();
    printf("AUTHORED_RESULT_CLASSIFICATION_PASS positives=%u rejects=%u assertions=%u consumed_flag_rejects=1 two_sites=1 successor_dispatches=0 cpu1_retirements=0\n",
        positives, rejects, assertions);
    return 0;
}
