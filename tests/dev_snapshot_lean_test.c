/* Loading a lean snapshot restores the scheduler fields and keeps the receiving host's pointers.
 * CTest uses two sets of counters to stand in for separate processes. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Required by the inline flag helpers in dev_region_lean.h. */
static struct { uint32_t cpsr; } g_cpu;
#include "dev_snapshot_lean.h"

IvaliceRegionLean ivalice_region_lean_v1;

typedef struct Host {
    unsigned long long steps, thumb_steps, cycles[2];
    IvaliceLeanTrace trace[32];
} Host;

static unsigned char section[sizeof(IvaliceRegionLean)];
static unsigned calls;
static int failures;

static void check(int ok, const char* what) {
    if (!ok) {
        fprintf(stderr, "region snapshot failed: %s\n", what);
        ++failures;
    }
}

static void blob(DevSnap* snapshot, const char* name, void* data, size_t size) {
    if (strcmp(name, "ivalice_region_lean_v1") || size != sizeof(section) || ++calls != 1) {
        fputs("unexpected region section name, size or count\n", stderr);
        exit(EXIT_FAILURE);
    }
    if (snapshot->saving) {
        memcpy(section, data, size);
    } else {
        memcpy(data, section, size);
    }
}

static void walk(int saving) {
    DevSnap snapshot = {0};
    snapshot.saving = saving;
    snapshot.blob = blob;
    calls = 0;
    snapshot_region_lean(&snapshot);
    check(calls == 1, "missing section");
}

static void check_scalars(const IvaliceRegionLean* state, const IvaliceRegionLean* saved) {
    check(state->ok == saved->ok && state->pre_ok == saved->pre_ok &&
          state->exit == saved->exit && state->turn_steps == saved->turn_steps &&
          state->cycle_limit == saved->cycle_limit && state->step_limit == saved->step_limit &&
          state->continued == saved->continued, "scheduler scalars");
}

static void check_bindings(const IvaliceRegionLean* host, const char* phase) {
    const IvaliceRegionLean* live = &ivalice_region_lean_v1;
    /* Compare object bytes even for a legacy reader loading zeroed slots. */
    check(!memcmp(&live->steps, &host->steps, sizeof(host->steps)) &&
          !memcmp(&live->thumb_steps, &host->thumb_steps, sizeof(host->thumb_steps)) &&
          !memcmp(&live->cycles, &host->cycles, sizeof(host->cycles)) &&
          !memcmp(&live->trace, &host->trace, sizeof(host->trace)), phase);
}

int main(void) {
    Host writer = {0}, reader = {0};
    const IvaliceRegionLean first = {1, 1, 2, 13, 37, 89, 233,
                                     &writer.steps, &writer.thumb_steps, writer.cycles, writer.trace};
    const IvaliceRegionLean second = {0, 0, 0, 0, 0, 0, 0,
                                      &reader.steps, &reader.thumb_steps, reader.cycles, reader.trace};
    const size_t prefix = offsetof(IvaliceRegionLean, steps);
    unsigned char original[sizeof(section)];

    /* Old writers copied every byte of the live struct, including padding. */
    ivalice_region_lean_v1 = first;
    memcpy(original, &ivalice_region_lean_v1, sizeof(original));
    walk(1);
    check(!memcmp(section, original, sizeof(original)), "legacy section bytes changed");
    check_scalars(&ivalice_region_lean_v1, &first);
    check_bindings(&first, "save replaced writer bindings");

    memcpy(section, original, sizeof(section));
    ivalice_region_lean_v1 = second;
    walk(0);
    check_scalars(&ivalice_region_lean_v1, &first);
    check_bindings(&second, "legacy load replaced reader bindings");

    memset(section + prefix, 0, sizeof(section) - prefix);
    ivalice_region_lean_v1 = second;
    walk(0);
    check_scalars(&ivalice_region_lean_v1, &first);
    check_bindings(&second, "zero-tail load replaced reader bindings");
    if (failures) {
        return EXIT_FAILURE;
    }
    puts("DEV_SNAPSHOT_LEAN_PASS");
    return EXIT_SUCCESS;
}
