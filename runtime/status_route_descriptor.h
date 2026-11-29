#ifndef IVALICE_STAGED_STATUS_ROUTE_DESCRIPTOR_H
#define IVALICE_STAGED_STATUS_ROUTE_DESCRIPTOR_H
#include "ivalice_native_exmem_stage.h"
#include "ivalice_native_arm_bridge.h"

enum { SRD_VERSION = 1, SRD_PREFIX23 = 23, SRD_RETURN25 = 25, SRD_MAX_SITES = 25, SRD_STOPS = 4 };
/* TRUSTED immutable package configuration, never a user-data admission format.
 * No caller-supplied instruction words, kinds, edges, counts or metadata masks.
 * The verifier must authenticate/bind this entire profile, function/CPU bindings,
 * exact generated banks and source/emission identities BEFORE calling this API.
 * It must prove the guarded inline MSR byte-mask255 path and keep every binding
 * live/immutable for the admitted lifetime. const/pointer identity is not proof.
 * Function pointers here are compared only; only the two trusted CPU metadata
 * callbacks are invoked. This API grants no original execution authorization.
 */
typedef struct StatusRouteProfile {
    uint32_t version, variant;
    uint32_t pc[SRD_MAX_SITES], stop[SRD_STOPS], stop_word[SRD_STOPS];
    uint32_t literal_pc[2], literal_value[2], peer_pc;
    uint32_t caller_imm8, caller_rotate4, caller_value;
    uint32_t outer_save, nested_save;
    uint32_t body_source[4], body_destination[4];
    uint32_t nested_source[4], nested_destination[4];
    void (*function[SRD_MAX_SITES])(void);
    unsigned (*compiled_cpu[2])(void);
} StatusRouteProfile;
/* Separate trusted preservation authority: exact already-accepted origin targets,
 * bound to prior source/admission facts, never reconstructed from observed output.
 * The permitted live target set is EXACTLY origin union this fixed route delta.
 * This does not enlarge the dedicated CPU0 route bank (27/23 or28/25).
 */
typedef struct StatusRouteOriginTargets {
    const IvnTarget *targets;
    size_t count;
} StatusRouteOriginTargets;

/* Fixed23 instructions only: LDR r1;non-S MOV r0,#encoded-immediate;MOV r2,#0;BL;LDR r12;
 * MOV r3,#0;BX r12;STMDB sp!,6words;4 MOVs from r0..r3;BL;
 * STMDB sp!,8words;4 copies;BEQ;BL;MRS r0;
 * non-S ORR r1,r0,#128;control-only MSR r1. Stop before next instruction.
 * PC groups must be contiguous internally. RETURN25 appends only non-S
 * AND r0,r0,#128 and BX lr, returning to third CALL+4 before its unexecuted MOV.
 * PREFIX23:23steps/16data/4events; RETURN25:25steps/16data/5events.
 * Both reserve peak+3 frames; RETURN25 ends at+2. This API does not execute.
 * PREFIX23 has4distinct sealed return/stop words. RETURN25 has3distinct words;
 * stop[3]==stop[2] and stop_word[3]==stop_word[2], with no duplicate bank site.
 * All stop words are separately source-proven exact unexecuted bytes, not opcodes
 * admitted by the profile. Their metadata is fn-null DATA; they never dispatch.
 * Outer save = LR +5 callee registers R4..R11. Nested save = LR+R3+
 * 6 callee registers, including the outer5. Destinations are distinct within
 * each group and belong to its saved callee set; group allocations independent.
 * Each source array is a permutation of R0..R3. Body copies never set flags;
 * the nested copy sourced from R3 is the sole MOVS, without shift.
 * Args R0..R3, branch R12, SP/LR and status R0/R1 are fixed.
 * Known literal data may retain R or RW byte permissions; code remains exact
 * RX and stack writes exact RW. Literal permissions are never normalized.
 * Inactive [0,4),known0/SPSR-known0 bank placeholders remain raw witnesses;
 * this System-only route never maps or consumes those unavailable bank values.
 * Caller imm8<=255/rotate4<=15 preserve the exact ARM immediate encoding;
 * caller_value must equal ROR32(imm8,2*rotate4), independently source-bound.
 */
IvnResult status_route_profile_validate(const StatusRouteProfile *trusted_profile);
/* Read-only guard; requires exact27/23 PREFIX23 or28/25 RETURN25 CPU0 route bank. CPU1 may have
 * no sites/edges here; its held delay has two separately checked Thumb targets.
 * Success does not establish profile authority, runtime equivalence or dispatch.
 * All caller storage must be valid/stable. Both failure/success preserve state.
 */
IvnResult status_route_descriptor_preflight(const IvnStateCopy*, const IvnArmBridge*,
    const StatusRouteProfile *trusted_profile, const StatusRouteOriginTargets*,
    uint32_t effective_status_mask);
#endif
