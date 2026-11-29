#include "result_classification.h"
#include <string.h>

static IvnResult words(const IvnResultClassificationProfile *p, uint32_t out[2])
{
    if (!p || p->version != 1 || p->destination < 4 || p->destination > 11 ||
        p->entry > UINT32_MAX - 12u || (p->entry & 3u) ||
        p->stop[0] != p->entry + 8u || !p->function[0] || !p->function[1] ||
        p->function[0] == p->function[1] || !p->compiled_cpu[0] ||
        !p->compiled_cpu[1]) return IVN_INVALID;
    for (unsigned i = 0; i < 2; ++i)
        if ((p->stop[i] & 3u) || p->stop[i] > UINT32_MAX - 3u ||
            p->stop[i] == p->entry || p->stop[i] == p->entry + 4u)
            return IVN_INVALID;
    if (p->stop[0] == p->stop[1]) return IVN_INVALID;
    int64_t delta = (int64_t)p->stop[1] - ((int64_t)p->entry + 12);
    if (delta % 4 || delta < -INT64_C(33554432) || delta > INT64_C(33554428))
        return IVN_UNSUPPORTED;
    out[0] = UINT32_C(0xe1b00000) | (p->destination << 12);
    out[1] = UINT32_C(0x1a000000) | ((uint32_t)(delta / 4) & UINT32_C(0xffffff));
    return IVN_OK;
}

IvnResult ivn_result_classification_profile(const IvnResultClassificationProfile *p)
{
    uint32_t expected[2];
    return words(p, expected);
}

static IvnResult code(const IvnWorld *w, uint32_t pc, uint32_t word, uint32_t *physical)
{
    IvnResult z = ivn_check_instruction(w, 0, pc, 4, word);
    if (z != IVN_OK) return z;
    for (size_t i = 0; i < w->map_count; ++i) {
        const IvnMap *m = w->maps + i;
        if (m->cpu || pc < m->guest || (uint64_t)pc + 4 > (uint64_t)m->guest + m->size)
            continue;
        *physical = m->physical + pc - m->guest;
        for (size_t j = 0; j < w->region_count; ++j) {
            const IvnRegion *r = w->regions + j;
            if (*physical < r->physical ||
                (uint64_t)*physical + 4 > (uint64_t)r->physical + r->size) continue;
            size_t offset = *physical - r->physical;
            for (unsigned k = 0; k < 4; ++k)
                if (r->permissions[offset + k] != (IVN_R | IVN_X)) return IVN_MEMORY;
            return IVN_OK;
        }
    }
    return IVN_MEMORY;
}

IvnResult ivn_result_classification_preflight(
    const IvnWorld *w, const IvnEventJournal *j, const IvnArmBridge *b,
    const IvnResultClassificationProfile *p)
{
    if (!w || !j || !b || !p) return IVN_INVALID;
    IvnResult z = ivn_state_storage_separate(p, sizeof(*p), w, j);
    if (z != IVN_OK) return z;
    z = ivn_state_storage_separate(b, sizeof(*b), w, j);
    if (z != IVN_OK) return z;
    uint32_t expected[2];
    z = words(p, expected);
    if (z != IVN_OK) return z;
    const IvaliceNativeCpuContext *c = w->cpu, *peer = w->cpu + 1;
    const IvnPortDelayPending *pending = &w->port_pending;
    if (b->world != w || !w->prepared || c->r[15] != p->entry || c->blocked || c->halted ||
        (c->cpsr & 0xbfu) != 0x9fu || c->deadline || !peer->blocked || peer->halted ||
        !pending->active || w->event_count || w->ipc.master_enable[0] ||
        w->ipc.master_enable[1]) return IVN_UNSUPPORTED;
    if ((c->known & 0xe001u) != 0xe001u) return IVN_UNKNOWN_VALUE;
    if ((peer->known & 0xe000u) != 0xe000u || peer->depth != pending->depth ||
        peer->r[15] != w->port_delay.pc || peer->continuation != w->port_delay.pc + 2u ||
        peer->r[13] != pending->sp || peer->r[14] != pending->lr ||
        (peer->cpsr & 255u) != pending->control ||
        memcmp(peer->frames, pending->frames, peer->depth * sizeof(IvnFrame))) return IVN_RETURN;
    if (c->step_limit - c->steps < 2 || w->time_limit - w->now < 2 ||
        w->turn_limit - w->turns < 2 || peer->deadline <= w->now ||
        peer->deadline - w->now <= 2 || b->compiled_instructions[0] > UINT64_MAX - 2u ||
        b->cycles[0] >= UINT64_MAX - 2u)
        return IVN_LIMIT;
    for (unsigned cpu = 0; cpu < 2; ++cpu)
        if (b->bank[cpu].cpu != cpu || b->bank[cpu].compiled_cpu != p->compiled_cpu[cpu] ||
            p->compiled_cpu[cpu]() != cpu) return IVN_UNSUPPORTED;
    if (b->bank[0].site_count != 4 || b->bank[0].edge_count != 3 ||
        b->bank[1].site_count || b->bank[1].edge_count) return IVN_UNSUPPORTED;
    z = ivn_state_storage_separate(b->bank[0].sites, 4 * sizeof(IvnArmSite), w, j);
    if (z != IVN_OK) return z;
    z = ivn_state_storage_separate(b->bank[0].edges, 3 * sizeof(IvnArmEdge), w, j);
    if (z != IVN_OK) return z;
    uint32_t pcs[4] = {p->entry, p->entry + 4u, p->stop[0], p->stop[1]}, physical[4];
    for (unsigned i = 0; i < 4; ++i) {
        const IvnArmSite *site = NULL;
        for (unsigned k = 0; k < 4; ++k)
            if (b->bank[0].sites[k].pc == pcs[i]) {
                if (site) return IVN_UNSUPPORTED;
                site = b->bank[0].sites + k;
            }
        uint32_t word = i < 2 ? expected[i] : p->stop_word[i - 2];
        if (!site || site->word != word || site->thumb || site->register_list ||
            site->reads != (i == 0 ? 1u : 0u) ||
            site->writes != (i == 0 ? 1u << p->destination : 0u) ||
            site->flags_required != (i == 1 ? IVN_Z : 0u) ||
            site->kind != (uint32_t)(i == 1 ? IVNA_BRANCH : IVNA_DATA) ||
            site->fn != (i < 2 ? p->function[i] : NULL)) return IVN_UNSUPPORTED;
        z = code(w, pcs[i], word, physical + i);
        if (z != IVN_OK) return z;
        for (unsigned k = 0; k < i; ++k)
            if ((uint64_t)physical[i] < (uint64_t)physical[k] + 4 &&
                (uint64_t)physical[k] < (uint64_t)physical[i] + 4) return IVN_MEMORY;
    }
    const IvnArmEdge edges[3] = {{pcs[0], pcs[1]}, {pcs[1], pcs[2]}, {pcs[1], pcs[3]}};
    for (unsigned i = 0; i < 3; ++i) {
        unsigned matches = 0;
        for (unsigned k = 0; k < 3; ++k)
            matches += b->bank[0].edges[k].from == edges[i].from &&
                b->bank[0].edges[k].to == edges[i].to;
        if (matches != 1) return IVN_UNSUPPORTED;
    }
    return IVN_OK;
}
