#include "graphics_snapshot.h"
#include <string.h>

typedef struct SnapshotSpan { const void *pointer; size_t length; } SnapshotSpan;

static int checked_span(const void *pointer, size_t count, size_t unit,
                        SnapshotSpan *result)
{
    if (count > SIZE_MAX / unit) return 0;
    size_t length = count * unit;
    if (length && (!pointer || (uintmax_t)length >
        (uintmax_t)(UINTPTR_MAX - (uintptr_t)pointer))) return 0;
    *result = (SnapshotSpan){pointer, length};
    return 1;
}

static int spans_overlap(SnapshotSpan a, SnapshotSpan b)
{
    if (!a.length || !b.length) return 0;
    uintptr_t x = (uintptr_t)a.pointer, y = (uintptr_t)b.pointer;
    return x <= y ? (uintmax_t)(y-x) < (uintmax_t)a.length :
                    (uintmax_t)(x-y) < (uintmax_t)b.length;
}

static int address_span(uint32_t start, uint32_t size)
{
    return size && (uint64_t)start + size <= UINT64_C(0x100000000);
}

IvnRgb555SnapshotStatus ivn_rgb555_snapshot_copy(
    const IvnWorld *world, const IvnEventJournal *journal,
    const IvnRgb555SnapshotRequest *request, IvnRgb555Snapshot *snapshot)
{
    SnapshotSpan output, roots[3], regions, maps, targets, events;
    if (!world || !journal || !request || !snapshot) return IVN_RGB555_INVALID;
    if (!checked_span(snapshot, 1, sizeof(*snapshot), &output) ||
        !checked_span(world, 1, sizeof(*world), &roots[0]) ||
        !checked_span(journal, 1, sizeof(*journal), &roots[1]) ||
        !checked_span(request, 1, sizeof(*request), &roots[2]))
        return IVN_RGB555_OVERFLOW;
    for (unsigned i=0; i<3; ++i)
        if (spans_overlap(output, roots[i])) return IVN_RGB555_OVERLAP;
    if (!checked_span(world->regions, world->region_count, sizeof(IvnRegion), &regions) ||
        !checked_span(world->maps, world->map_count, sizeof(IvnMap), &maps) ||
        !checked_span(world->targets, world->target_count, sizeof(IvnTarget), &targets) ||
        !checked_span(journal->events, journal->capacity, sizeof(IvnEvent), &events))
        return IVN_RGB555_OVERFLOW;
    SnapshotSpan arrays[4] = {regions, maps, targets, events};
    for (unsigned i=0; i<4; ++i)
        if (spans_overlap(output, arrays[i])) return IVN_RGB555_OVERLAP;
    if (journal->count > journal->capacity) return IVN_RGB555_INVALID;
    /* Protect all declared storage, not just the selected map/region. */
    for (size_t i=0; i<world->region_count; ++i) {
        const IvnRegion *region = &world->regions[i];
        if (!address_span(region->physical, region->size)) return IVN_RGB555_INVALID;
        const uint8_t *pointers[3] = {region->bytes, region->state, region->permissions};
        for (unsigned j=0; j<3; ++j) {
            SnapshotSpan backing;
            if (!checked_span(pointers[j], region->size, 1, &backing))
                return IVN_RGB555_OVERFLOW;
            if (spans_overlap(output, backing)) return IVN_RGB555_OVERLAP;
        }
    }
    for (size_t i=0; i<world->map_count; ++i) {
        const IvnMap *map = &world->maps[i];
        if (map->cpu>1 || !address_span(map->guest, map->size) ||
            !address_span(map->physical, map->size) || !map->permissions ||
            (map->permissions & ~7u)) return IVN_RGB555_INVALID;
    }
    if (request->cpu>1 || (request->guest & 1u) || (request->stride & 1u) ||
        request->stride<512 || (request->backdrop & 0x8000u)) return IVN_RGB555_INVALID;
    if (request->stride > (SIZE_MAX-512u)/255u) return IVN_RGB555_OVERFLOW;
    size_t needed = 255u*request->stride+512u;
    if (request->length < needed) return IVN_RGB555_SHORT_SOURCE;
    uint64_t available = UINT64_C(0x100000000)-request->guest;
    if ((uintmax_t)request->length > available) return IVN_RGB555_OVERFLOW;
    uint64_t end = (uint64_t)request->guest + needed;
    const IvnMap *selected = NULL;
    for (size_t i=0; i<world->map_count; ++i) {
        const IvnMap *map = &world->maps[i];
        if (map->cpu != request->cpu) continue;
        uint64_t map_end = (uint64_t)map->guest+map->size;
        if (request->guest < map_end && map->guest < end) {
            if (selected || map->guest>request->guest || map_end<end)
                return IVN_RGB555_MAPPING;
            selected = map;
        }
    }
    if (!selected) return IVN_RGB555_MAPPING;
    if (!(selected->permissions & IVN_R)) return IVN_RGB555_UNREADABLE;
    uint64_t physical = (uint64_t)selected->physical + (request->guest-selected->guest);
    uint64_t physical_end = physical+needed;
    const IvnRegion *backing = NULL;
    for (size_t i=0; i<world->region_count; ++i) {
        const IvnRegion *region = &world->regions[i];
        uint64_t region_end = (uint64_t)region->physical+region->size;
        if (physical < region_end && region->physical < physical_end) {
            if (backing || region->physical>physical || region_end<physical_end)
                return IVN_RGB555_MAPPING;
            backing = region;
        }
    }
    if (!backing) return IVN_RGB555_MAPPING;
    size_t offset = (size_t)(physical-backing->physical);
    for (size_t row=0; row<256u; ++row)
        for (size_t column=0; column<512u; ++column) {
            size_t index = offset+row*request->stride+column;
            unsigned permission = backing->permissions[index];
            if (permission & ~7u) return IVN_RGB555_INVALID;
            if (!(permission & IVN_R)) return IVN_RGB555_UNREADABLE;
            if (backing->state[index]>IVN_SCRATCH) return IVN_RGB555_INVALID;
            if (backing->state[index]!=IVN_KNOWN) return IVN_RGB555_UNKNOWN;
        }
    for (size_t row=0; row<256u; ++row)
        memcpy(snapshot->pixels+row*512u, backing->bytes+offset+row*request->stride, 512u);
    snapshot->backdrop = request->backdrop;
    return IVN_RGB555_OK;
}
