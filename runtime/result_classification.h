/* Fixed two-operation applicability contract, never original RUN authority. */
#ifndef IVALICE_RESULT_CLASSIFICATION_H
#define IVALICE_RESULT_CLASSIFICATION_H
#include "ivalice_native_arm_bridge.h"
#include "ivalice_native_exmem_stage.h"

typedef struct IvnResultClassificationProfile {
    uint32_t version, entry, destination, stop[2], stop_word[2];
    void (*function[2])(void);
    unsigned (*compiled_cpu[2])(void);
} IvnResultClassificationProfile;

/* Trusted, immutable source/function/CPU bindings, authenticated externally.
 * Fixed AL MOVS destination,R0 (unshifted, destination R4..R11), then BNE.
 * stop[0]=entry+8; stop[1]=source-bound nonzero edge. Both are ARM DATA sites
 * with NULL functions, never dispatched. Exact bank: 4 sites, 3 edges; CPU1 empty.
 * Does not authenticate an arbitrary profile or admit/seal code/targets.
 * CPU identity callbacks must be trusted pure metadata functions.
 */
IvnResult ivn_result_classification_profile(
    const IvnResultClassificationProfile *);

/* Read-only applicability only: prepared System/ARM/I=1 CPU0; F may be 0 or 1.
 * Known R0/SP/LR/PC; NZCV knownness may be zero/partial/full. MOVS defines NZ,
 * preserving C/V raw bits AND knownness. Held peer/pending witness preserved.
 * Requires room for exactly 2 CPU0 retirements/logical ticks/turns, no data/events.
 * The bound checked timing model selects ARM9 class0: each site charges 1 modeled
 * cycle. cycles[0]<=UINT64_MAX-3 keeps both ticks strictly below the fast limit;
 * this is a model/input binding obligation, not physical DS timing fidelity.
 * All four code words must already be known exact RX, with disjoint physical
 * spans. Full raw CPU/bank/frame/memory/history preservation remains an endpoint
 * obligation; this function creates no expected world, W capture or run gate.
 * All objects/spans must be truthful stable live storage. Function/CPU identity,
 * checked-hook/fast-window bindings, origin target authority and actual219
 * provenance remain enclosing authenticated-package/live-gate obligations.
 * Success and failure leave every input unchanged. No native site callback runs.
 */
IvnResult ivn_result_classification_preflight(
    const IvnWorld *, const IvnEventJournal *, const IvnArmBridge *,
    const IvnResultClassificationProfile *);
#endif
