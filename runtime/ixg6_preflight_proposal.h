#ifndef IVALICE_STAGED_IXG6_PREFLIGHT_PROPOSAL_H
#define IVALICE_STAGED_IXG6_PREFLIGHT_PROPOSAL_H
/* Staged fixed6 preflight. The adopted Phase1 ABI is unchanged; no dispatch. */
#include "ivalice_native_arm_bridge.h"
#include "ivalice_native_continuation.h"

enum { IXG6_PROFILE_VERSION = 1, IXG6_INSTRUCTIONS = 6 };

/* Independently package-authenticated, immutable source bindings. No arbitrary
 * opcode/register/count fields. Fixed MOV5,0; MOV0,9; MOV1,8; BL; SWP0,0,[1];
 * BXLR. All ARM/AL,non-S. pc0..3 and pc4..5 are contiguous groups.
 * stop=pc3+4. Exact stop_word is source-proven/R|X but never dispatched.
 * Neither A,V nor W may be supplied/authorized by this profile.
 */
typedef struct Ixg6ProfileProposal {
    uint32_t version, pc[IXG6_INSTRUCTIONS], stop_word, peer_pc;
    void (*function[IXG6_INSTRUCTIONS])(void);
    unsigned (*compiled_cpu[2])(void);
} Ixg6ProfileProposal;

/* Exact separately authenticated accepted-origin targets, not a copy of observed
 * output targets. Live targets must equal deduplicated union(origin,route delta).
 */
typedef struct Ixg6OriginTargetsProposal {
    const IvnTarget *targets;
    size_t count;
} Ixg6OriginTargetsProposal;

enum Ixg6StorageRoleProposal {
    IXG6_PLAN_STORAGE, IXG6_EXPECTED_RESERVED_STORAGE,
    IXG6_WITNESS_STORAGE, IXG6_OTHER_BOUND_STORAGE
};
typedef struct Ixg6ProtectedExtentProposal {
    const void *base;
    size_t size;
    enum Ixg6StorageRoleProposal role;
} Ixg6ProtectedExtentProposal;

/* Independent reserved allocations may precede W-based expected materialization.
 * Extents include COMPLETE storage/capacities/guards,not merely live elements:
 * plan/path/spans; expected world/journal/maps/targets/byte/state/permission
 * allocations; retained source/entry witnesses; all other bound mutable/immutable
 * observer storage. IXG6_WITNESS_STORAGE names pre-existing witness storage,
 * not the separate output object (whose full sizeof span is checked directly).
 * Mandatory typed plan members are also checked directly.
 * Allocation ownership/completeness is an enclosing verifier obligation,not a
 * conclusion from a role tag or a caller assertion. No new guest/local caps.
 */
typedef struct Ixg6ProtectionProposal {
    const IvnContinuationPlan *plan;
    const Ixg6ProtectedExtentProposal *extents;
    size_t count;
} Ixg6ProtectionProposal;

/* Fresh actual-H INPUT witness,never a serialized-world/admission token. H must
 * remain unchanged until the separately checked continuation. No borrowed data
 * pointers,guessed memory,expected outputs or replacement seed is returned.
 */
typedef struct Ixg6InputWitnessProposal {
    uint32_t address, physical_address, old_word, replacement, saved_irq;
} Ixg6InputWitnessProposal;

/* Guard+capture API; profile/authority/storage ownership is externally bound.
 * actual_h213 must be the still-live verified producer result,not expectations.
 * Requires known mask0xa301; System/ARM/I=1; depth5/peak6; flags_known may be
 * zero/partial/full and is preserved raw. Exact6steps,2data,2events; held peer
 * deadline>H.now+6; inherited/local limits remain unchanged. No native callback.
 * Safe order: validate all objects/maps/tags/resources/physical+host aliases and
 * witness destination BEFORE reading A's four bytes. CaptureW last without
 * ivn_read_memory charging; commit witness ONLY after every check succeeds.
 * On failure witness and every input byte remain unchanged. On success only
 * witness is written,disjoint from ALL actual/profile/bridge/origin/protection/
 * plan/expected/source-witness storage. No C callback/site dispatch or ABI-global
 * mutation. Checked-hook/inert-fast-bus proof remains an enclosing image binding.
 * Trusted compiler-identity callbacks,if invoked,must be pure metadata functions.
 * CPU1 view is dedicated/empty,with exact pinned compiled identity. Live stack
 * suffixes use current known CPU.r13 for active banks and known bank.sp for
 * available inactive banks. Only exact inactive[0,4),known0/SPSR-known0 placeholders
 * are skipped; raw unavailable payloads are preserved,not read as stack pointers.
 * plan.after/after_history name the independent reserved valid H-copy at capture,
 * not a completed W-derived endpoint. Its complete storage is protected; endpoint
 * materialization/final immutable admission remain the enclosing integrator's job.
 */
IvnResult ixg6_preflight_capture_proposed(
    const IvnStateCopy *actual_h213, const IvnArmBridge *bridge,
    const Ixg6ProfileProposal *trusted_profile,
    const Ixg6OriginTargetsProposal *trusted_origin_targets,
    const Ixg6ProtectionProposal *trusted_protection,
    Ixg6InputWitnessProposal *witness);

#endif
