#include "ivalice_native_result_classification.h"
#include "ivalice_native_checked_bus.h"
#include "ivalice_native_schedule.h"
#include <stdlib.h>
#include <string.h>

static int target_equal(const IvnTarget *a, const IvnTarget *b)
{ return a->cpu == b->cpu && a->pc == b->pc && a->thumb == b->thumb && a->mode == b->mode; }

static IvnResult full_guards(const IvnStateCopy *s)
{
    /* This wrapper preserves the complete retained observer allocation. Refuse
     * a narrowed declared view before allocating, copying, comparing or checking
     * metadata separation against that view. Both extents must mean the same
     * thing; the ordinary state-copy API allocates from the declared capacity. */
    if (!s || s->journal.capacity != s->journal_capacity ||
        s->journal_capacity > 65536 || s->journal_capacity > SIZE_MAX / sizeof(IvnEvent)) return IVN_INVALID;
    return ivn_state_guards(s);
}

static IvnResult copy_full(IvnStateCopy *out, const IvnStateCopy *in)
{
    IvnResult z = full_guards(in);
    if (z != IVN_OK) return z;
    z = ivn_state_copy(out, &in->world, &in->journal);
    if (z == IVN_OK) memcpy(out->events, in->events, in->journal_capacity * sizeof(IvnEvent));
    return z;
}

static IvnResult equal_full(const IvnStateCopy *a, const IvnStateCopy *b)
{
    IvnResult z = full_guards(a); if (z != IVN_OK) return z;
    z = full_guards(b); if (z != IVN_OK) return z;
    z = ivn_state_equal(&a->world, &a->journal, &b->world, &b->journal);
    if (z == IVN_OK && (a->journal_capacity != b->journal_capacity ||
        memcmp(a->events, b->events, a->journal_capacity * sizeof(IvnEvent)) ||
        memcmp(a->world.events, b->world.events, sizeof(a->world.events)))) return IVN_INVALID;
    return z;
}

static IvnResult package_storage(const IvnStateCopy *a, const IvnArmBridge *b,
                                const IvnResultClassificationPackage *p)
{
    if (!a || !b || !p || !p->profile || !p->origin_targets || !p->producer_bank ||
        p->origin_count > 65532 || p->bank[0].site_count != 4 ||
        p->bank[0].edge_count != 3 || p->bank[1].site_count || p->bank[1].edge_count ||
        b->world != &a->world) return IVN_INVALID;
    IvnResult z = full_guards(a);
    if (z != IVN_OK) return z;
    const void *objects[] = {p, p->profile, p->origin_targets, p->bank[0].sites, p->bank[0].edges, b, p->producer_bank};
    size_t lengths[] = {sizeof(*p), sizeof(*p->profile), p->origin_count * sizeof(IvnTarget),
        4 * sizeof(IvnArmSite), 3 * sizeof(IvnArmEdge), sizeof(*b), 2 * sizeof(IvnArmBank)};
    uintptr_t witness = (uintptr_t)p->producer_bank, active = (uintptr_t)b;
    if (2 * sizeof(IvnArmBank) > UINTPTR_MAX - witness || sizeof(*b) > UINTPTR_MAX - active ||
        (witness < active + sizeof(*b) && active < witness + 2 * sizeof(IvnArmBank))) return IVN_INVALID;
    for (unsigned i = 0; i < 7; ++i) {
        if (!lengths[i]) return IVN_INVALID;
        z = ivn_state_storage_separate(objects[i], lengths[i], &a->world, &a->journal);
        if (z != IVN_OK) return z;
    }
    for (unsigned cpu = 0; cpu < 2; ++cpu) {
        const IvnArmBank *old = p->producer_bank + cpu;
        if (old->site_count > 65536 || old->edge_count > 65536) return IVN_INVALID;
        if (old->site_count) {
            z = ivn_state_storage_separate(old->sites, old->site_count * sizeof(IvnArmSite), &a->world, &a->journal);
            if (z != IVN_OK) return z;
        }
        if (old->edge_count) {
            z = ivn_state_storage_separate(old->edges, old->edge_count * sizeof(IvnArmEdge), &a->world, &a->journal);
            if (z != IVN_OK) return z;
        }
    }
    return ivn_result_classification_profile(p->profile);
}

static int physical_overlap(uint32_t a, uint64_t n, uint32_t b, uint64_t m)
{ return (uint64_t)a < (uint64_t)b + m && (uint64_t)b < (uint64_t)a + n; }

static IvnResult physical_window(const IvnWorld *w, unsigned cpu, uint32_t address,
    uint32_t size, uint32_t *physical, IvnRegion **region, size_t *offset)
{
    const IvnMap *map = NULL; IvnRegion *backing = NULL;
    if (!size || (uint64_t)address + size > UINT64_C(0x100000000)) return IVN_MEMORY;
    for (size_t i = 0; i < w->map_count; ++i)
        if (w->maps[i].cpu == cpu && address >= w->maps[i].guest &&
            (uint64_t)address + size <= (uint64_t)w->maps[i].guest + w->maps[i].size) {
            if (map) return IVN_MEMORY; map = w->maps + i;
        }
    if (!map) return IVN_MEMORY;
    *physical = map->physical + address - map->guest;
    for (size_t i = 0; i < w->region_count; ++i)
        if (*physical >= w->regions[i].physical &&
            (uint64_t)*physical + size <= (uint64_t)w->regions[i].physical + w->regions[i].size) {
            if (backing) return IVN_MEMORY; backing = w->regions + i;
        }
    if (!backing) return IVN_MEMORY;
    *region = backing; *offset = *physical - backing->physical; return IVN_OK;
}

static IvnResult sealing_ownership(const IvnWorld *w, const uint32_t code[4])
{
    /* Accepted exchange postcondition: R1/R8 retain its validated data address.
     * Protect that known RW word, peer service/return and every available live
     * stack suffix from host RX admission. No extra data value is consumed. */
    const IvaliceNativeCpuContext *c = w->cpu;
    if ((c->known & 0x102u) != 0x102u || c->r[1] != c->r[8] || (c->r[1] & 3u)) return IVN_UNKNOWN_VALUE;
    uint32_t physical; IvnRegion *region; size_t offset;
    IvnResult z = physical_window(w, 0, c->r[1], 4, &physical, &region, &offset);
    if (z != IVN_OK) return z;
    for (unsigned k = 0; k < 4; ++k)
        if (region->state[offset+k] != IVN_KNOWN || region->permissions[offset+k] != (IVN_R|IVN_W)) return IVN_MEMORY;
    for (unsigned i = 0; i < 4; ++i) if (physical_overlap(code[i],4,physical,4)) return IVN_MEMORY;
    z = physical_window(w, 1, w->port_delay.pc, 4, &physical, &region, &offset);
    if (z != IVN_OK) return z;
    for (unsigned i = 0; i < 4; ++i) if (physical_overlap(code[i],4,physical,4)) return IVN_MEMORY;
    for (unsigned cpu = 0; cpu < 2; ++cpu) for (unsigned bank = 0; bank < 3; ++bank) {
        const IvaliceNativeCpuContext *p = w->cpu + cpu; const IvnBank *b = p->banks + bank;
        unsigned mode = p->cpsr & 31u, active = mode == 31 ? 0u : mode == 18 ? 1u : 2u;
        uint32_t start;
        if (bank == active) {
            if (!(p->known & 0x2000u)) return IVN_UNKNOWN_VALUE;
            start = p->r[13];
        } else {
            if (!(b->known & 1u)) {
                if (!b->known && !b->spsr_known && !b->low && b->high == 4) continue;
                return IVN_UNKNOWN_VALUE;
            }
            start = b->sp;
        }
        while (start < b->high) {
            const IvnMap *map = NULL;
            for (size_t k = 0; k < w->map_count; ++k)
                if (w->maps[k].cpu == cpu && start >= w->maps[k].guest &&
                    (uint64_t)start < (uint64_t)w->maps[k].guest + w->maps[k].size) map = w->maps + k;
            if (!map) return IVN_MEMORY;
            uint64_t end = (uint64_t)map->guest + map->size;
            if (end > b->high) end = b->high;
            uint32_t size = (uint32_t)(end - start);
            z = physical_window(w,cpu,start,size,&physical,&region,&offset); if (z != IVN_OK) return z;
            for (unsigned i=0;i<4;++i) if (physical_overlap(code[i],4,physical,size)) return IVN_MEMORY;
            start = (uint32_t)end;
        }
    }
    return IVN_OK;
}

static IvnResult target_union(IvnStateCopy *a, const IvnResultClassificationPackage *p)
{
    if (a->world.target_count != p->origin_count) return IVN_INVALID;
    for (size_t i = 0; i < p->origin_count; ++i) {
        if (!target_equal(a->targets + i, p->origin_targets + i)) return IVN_INVALID;
        for (size_t k = 0; k < i; ++k)
            if (target_equal(p->origin_targets + k, p->origin_targets + i)) return IVN_INVALID;
    }
    size_t capacity = p->origin_count + 4;
    IvnTarget *values = malloc(capacity * sizeof(*values));
    if (!values) return IVN_LIMIT;
    size_t count = p->origin_count;
    memcpy(values, p->origin_targets, count * sizeof(*values));
    const uint32_t pcs[4] = {p->profile->entry, p->profile->entry + 4,
        p->profile->stop[0], p->profile->stop[1]};
    for (unsigned i = 0; i < 4; ++i) {
        IvnTarget next = {0, pcs[i], 0, 31}; unsigned found = 0;
        for (size_t k = 0; k < count; ++k) found += (unsigned)target_equal(values + k, &next);
        if (!found) values[count++] = next;
    }
    IvnTarget *exact = malloc(count * sizeof(*exact));
    if (!exact) { free(values); return IVN_LIMIT; }
    memcpy(exact, values, count * sizeof(*exact)); free(values);
    free(a->targets); a->targets = exact; a->target_count = count;
    a->world.targets = exact; a->world.target_count = count;
    return IVN_OK;
}

static IvnResult union_matches(const IvnStateCopy *a, const IvnResultClassificationPackage *p)
{
    if (a->world.target_count < p->origin_count || a->world.target_count > p->origin_count + 4)
        return IVN_INVALID;
    for (size_t i = 0; i < p->origin_count; ++i)
        if (!target_equal(a->targets + i, p->origin_targets + i)) return IVN_INVALID;
    size_t count = p->origin_count;
    const uint32_t pcs[4] = {p->profile->entry, p->profile->entry + 4,
        p->profile->stop[0], p->profile->stop[1]};
    for (unsigned i = 0; i < 4; ++i) {
        IvnTarget next = {0, pcs[i], 0, 31}; unsigned found = 0;
        for (size_t k = 0; k < count; ++k) found += (unsigned)target_equal(a->targets + k, &next);
        if (found > 1) return IVN_INVALID;
        if (!found) {
            if (count >= a->world.target_count || !target_equal(a->targets + count, &next)) return IVN_INVALID;
            ++count;
        }
    }
    return count == a->world.target_count ? IVN_OK : IVN_INVALID;
}

static IvnResult seal(IvnWorld *w, const IvnResultClassificationPackage *p, int write)
{
    IvnRegion *regions[4] = {0}; size_t offsets[4] = {0}; uint32_t physical_code[4];
    for (unsigned i = 0; i < 4; ++i) {
        const IvnArmSite *site = p->bank[0].sites + i;
        IvnResult z = ivn_check_instruction(w, 0, site->pc, 4, site->word);
        if (z != IVN_OK) return z;
        const IvnMap *map = NULL;
        for (size_t k = 0; k < w->map_count; ++k)
            if (!w->maps[k].cpu && site->pc >= w->maps[k].guest &&
                (uint64_t)site->pc + 4 <= (uint64_t)w->maps[k].guest + w->maps[k].size) map = w->maps + k;
        if (!map) return IVN_MEMORY;
        uint64_t physical = (uint64_t)map->physical + site->pc - map->guest;
        physical_code[i] = (uint32_t)physical;
        for (size_t k = 0; k < w->region_count; ++k)
            if (physical >= w->regions[k].physical && physical + 4 <=
                (uint64_t)w->regions[k].physical + w->regions[k].size) {
                regions[i] = w->regions + k; offsets[i] = (size_t)(physical - w->regions[k].physical);
            }
        if (!regions[i]) return IVN_MEMORY;
    }
    IvnResult ownership = sealing_ownership(w, physical_code);
    if (ownership != IVN_OK) return ownership;
    if (write) for (unsigned i = 0; i < 4; ++i)
        memset(regions[i]->permissions + offsets[i], IVN_R | IVN_X, 4);
    return IVN_OK;
}

IvnResult ivn_result_classification_admit(IvnStateCopy *a, IvnArmBridge *b,
                                        const IvnResultClassificationPackage *p)
{
    IvnResult z = package_storage(a, b, p);
    if (z != IVN_OK) return z;
    for (unsigned i = 0; i < 2; ++i) {
        const IvnArmBank *actual = b->bank + i, *old = p->producer_bank + i;
        if (actual->cpu != old->cpu || actual->compiled_cpu != old->compiled_cpu ||
            actual->sites != old->sites || actual->site_count != old->site_count ||
            actual->edges != old->edges || actual->edge_count != old->edge_count) return IVN_UNSUPPORTED;
    }
    const IvnArmSite *producer_stop = NULL;
    for (size_t i = 0; i < p->producer_bank[0].site_count; ++i)
        if (p->producer_bank[0].sites[i].pc == p->profile->entry) {
            if (producer_stop) return IVN_UNSUPPORTED;
            producer_stop = p->producer_bank[0].sites + i;
        }
    if (!producer_stop || producer_stop->word != (0xe1b00000u | (p->profile->destination << 12)) ||
        producer_stop->fn || producer_stop->kind != IVNA_DATA || producer_stop->thumb ||
        producer_stop->reads || producer_stop->writes || producer_stop->flags_required ||
        producer_stop->register_list) return IVN_UNSUPPORTED;
    uint32_t entry_physical; IvnRegion *entry_region; size_t entry_offset;
    z = physical_window(&a->world,0,p->profile->entry,4,&entry_physical,&entry_region,&entry_offset);
    if (z != IVN_OK) return z;
    for (unsigned i=0;i<4;++i)
        if (entry_region->state[entry_offset+i]!=IVN_KNOWN ||
            entry_region->permissions[entry_offset+i]!=(IVN_R|IVN_X)) return IVN_MEMORY;
    if (!ivn_checked_bus_inert()) return IVN_UNSUPPORTED;
    IvnStateCopy dry = {0}; z = copy_full(&dry, a);
    if (z == IVN_OK) z = target_union(&dry, p);
    if (z == IVN_OK) z = seal(&dry.world, p, 1);
    IvnArmBridge checked = *b; checked.world = &dry.world;
    checked.bank[0] = p->bank[0]; checked.bank[1] = p->bank[1];
    if (z == IVN_OK) z = ivn_result_classification_preflight(&dry.world, &dry.journal, &checked, p->profile);
    if (z == IVN_OK) z = seal(&a->world, p, 0);
    if (z == IVN_OK) {
        /* All allocations and failure-prone checks precede the commit. */
        free(a->targets); a->targets = dry.targets; a->target_count = dry.target_count;
        a->world.targets = a->targets; a->world.target_count = a->target_count; dry.targets = NULL;
        z = seal(&a->world, p, 1);
        if (z == IVN_OK) { b->bank[0] = p->bank[0]; b->bank[1] = p->bank[1]; }
    }
    ivn_state_release(&dry); return z;
}

IvnResult ivn_result_classification_expected(const IvnStateCopy *h, IvnStateCopy *e,
                                           const IvnResultClassificationPackage *p)
{
    if (!h || !e || !p || !p->profile) return IVN_INVALID;
    IvnResult z = full_guards(h); if (z != IVN_OK) return z;
    z = full_guards(e); if (z != IVN_OK) return z;
    z = ivn_state_separate(&h->world, &h->journal, &e->world, &e->journal); if (z != IVN_OK) return z;
    z = equal_full(h, e); if (z != IVN_OK) return z;
    z = ivn_state_storage_separate(p, sizeof(*p), &e->world, &e->journal); if (z != IVN_OK) return z;
    z = ivn_state_storage_separate(p->profile, sizeof(*p->profile), &e->world, &e->journal); if (z != IVN_OK) return z;
    z = ivn_result_classification_profile(p->profile); if (z != IVN_OK) return z;
    const IvaliceNativeCpuContext *c = h->world.cpu;
    if (!(c->known & 1u) || c->steps > UINT64_MAX - 2 || h->world.now > UINT64_MAX - 2 ||
        h->world.turns > UINT64_MAX - 2 || !h->world.quantum[0]) return IVN_INVALID;
    uint32_t input = c->r[0]; /* Fresh admitted INPUT, never a seeded expected word. */
    IvaliceNativeCpuContext *out = e->world.cpu;
    out->r[p->profile->destination] = input; out->known |= 1u << p->profile->destination;
    out->cpsr = (c->cpsr & ~(IVN_N | IVN_Z)) | (input & IVN_N) | (input == 0 ? IVN_Z : 0);
    out->flags_known |= IVN_N | IVN_Z; out->r[15] = p->profile->stop[input != 0];
    out->steps += 2; e->world.now += 2; e->world.turns += 2;
    unsigned q = h->world.quantum[0], r = h->world.next_cpu ? 0 : h->world.remaining;
    e->world.next_cpu = 0; e->world.remaining = r > 2 ? r - 2 : (q - (2 - r) % q) % q;
    return IVN_OK;
}

typedef struct ClassificationRun {
    IvnStateCopy *actual;
    IvnArmBridge *bridge;
    const IvnResultClassificationPackage *package;
    const IvnStateCopy *origin;
    uint64_t cycles[2], counts[2];
    uint32_t hashes[2];
    unsigned cursor;
} ClassificationRun;

static IvnResult classification_step(IvnWorld *w, unsigned cpu, void *opaque)
{
    ClassificationRun *r = opaque;
    if (cpu || w != &r->actual->world || r->cursor >= 2 ||
        w->cpu[0].r[15] != r->package->profile->entry + 4u * r->cursor ||
        !ivn_checked_bus_inert()) return IVN_UNSUPPORTED;
    uint64_t memory = w->cpu[0].memory_ops;
    IvnResult z = ivn_arm_step(r->bridge, 0);
    if (z != IVN_OK) return z;
    r->hashes[0] = (r->hashes[0] ^ (r->package->profile->entry + 4u * r->cursor)) * 16777619u;
    ++r->cursor;
    if (w->cpu[0].memory_ops != memory || w->event_count || !ivn_checked_bus_inert() ||
        !ivn_cpu_state_equal(w->cpu + 1, r->origin->world.cpu + 1) ||
        r->bridge->cycles[0] != r->cycles[0] + r->cursor || r->bridge->cycles[1] != r->cycles[1] ||
        r->bridge->compiled_instructions[0] != r->counts[0] + r->cursor ||
        r->bridge->compiled_instructions[1] != r->counts[1] ||
        r->bridge->path_hash[0] != r->hashes[0] || r->bridge->path_hash[1] != r->hashes[1]) return IVN_INVALID;
    return IVN_OK;
}

IvnResult ivn_result_classification_run(IvnStateCopy *a, IvnArmBridge *b,
                                      const IvnResultClassificationPackage *p)
{
    IvnResult z = package_storage(a, b, p); if (z != IVN_OK) return z;
    z = union_matches(a, p); if (z != IVN_OK) return z;
    z = ivn_result_classification_preflight(&a->world, &a->journal, b, p->profile);
    if (z != IVN_OK || !ivn_checked_bus_inert()) return z == IVN_OK ? IVN_UNSUPPORTED : z;
    IvnStateCopy origin = {0}, expected = {0};
    z = copy_full(&origin, a);
    if (z == IVN_OK) z = copy_full(&expected, a);
    if (z == IVN_OK) z = ivn_result_classification_expected(&origin, &expected, p);
    if (z == IVN_OK) z = equal_full(a, &origin);
    if (z == IVN_OK) z = ivn_state_guards(&origin);
    if (z == IVN_OK) z = ivn_state_guards(&expected);
    uint64_t cycles[2] = {b->cycles[0], b->cycles[1]}, counts[2] = {b->compiled_instructions[0], b->compiled_instructions[1]};
    uint32_t hashes[2] = {b->path_hash[0], b->path_hash[1]};
    const IvnNativeStep callbacks[2] = {classification_step, classification_step};
    ClassificationRun run = {a, b, p, &origin, {cycles[0], cycles[1]},
        {counts[0], counts[1]}, {hashes[0], hashes[1]}, 0};
    if (z == IVN_OK) z = ivn_run_counted_to_stop(&a->world, callbacks, &run, 0, expected.world.cpu[0].r[15]);
    if (z == IVN_DONE) {
        hashes[0] = ((hashes[0] ^ p->profile->entry) * 16777619u ^ (p->profile->entry + 4u)) * 16777619u;
        z = equal_full(a, &expected);
        if (z == IVN_OK && (run.cursor != 2 || b->world != &a->world ||
            b->cycles[0] != cycles[0] + 2 || b->cycles[1] != cycles[1] ||
            b->compiled_instructions[0] != counts[0] + 2 || b->compiled_instructions[1] != counts[1] ||
            b->path_hash[0] != hashes[0] || b->path_hash[1] != hashes[1] || !ivn_checked_bus_inert())) z = IVN_INVALID;
        if (z == IVN_OK) z = ivn_state_guards(a);
        if (z == IVN_OK) z = ivn_state_guards(&origin);
        if (z == IVN_OK) z = ivn_state_guards(&expected);
        if (z == IVN_OK) z = IVN_DONE;
    }
    ivn_state_release(&origin); ivn_state_release(&expected); return z;
}
