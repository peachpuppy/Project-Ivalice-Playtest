/* Fixed post-classification operation; no guest evaluator or state serializer. */
#ifndef IVALICE_NATIVE_POST_CLASSIFICATION_H
#define IVALICE_NATIVE_POST_CLASSIFICATION_H
#include "ivalice_native_result_classification.h"

enum { IVNP_SITES=21, IVNP_BOUNDARIES=2, IVNP_EDGES=23, IVNP_MAX_STEPS=14 };
enum IvnPostRole {
    IVNP_TEST_CALLBACK,IVNP_SKIP_CALLBACK,IVNP_STORE,
    IVNP_TEST_MASK,IVNP_COPY_MASK,IVNP_SELECT_MASK,IVNP_CALL_BOTH,IVNP_JOIN,IVNP_CALL_IRQ,
    IVNP_BOTH_MRS,IVNP_BOTH_BIC,IVNP_BOTH_ORR,IVNP_BOTH_MSR,IVNP_BOTH_AND,IVNP_BOTH_RETURN,
    IVNP_IRQ_MRS,IVNP_IRQ_BIC,IVNP_IRQ_ORR,IVNP_IRQ_MSR,IVNP_IRQ_AND,IVNP_IRQ_RETURN
};

typedef struct IvnPostClassificationProfile {
    uint32_t version,pc[IVNP_SITES],word[IVNP_SITES],stop[IVNP_BOUNDARIES],stop_word[IVNP_BOUNDARIES];
    unsigned test[2],restore,store_base,store_value,status,temp;
    void (*function[IVNP_SITES])(void);
    unsigned (*compiled_cpu[2])(void);
} IvnPostClassificationProfile;

typedef struct IvnPostClassificationPackage {
    const IvnPostClassificationProfile *profile;
    const IvnResultClassificationPackage *producer;
    const IvnTarget *origin_targets;size_t origin_count;
    IvnArmBank bank[2];
} IvnPostClassificationPackage;

/* Pointer-free informational record. Raw unavailable register bits are witnesses,
 * never usable inputs without their known mask. Not a restorable world or gate.
 * Case/image/manifest/attempt framing is a separate private harness obligation. */
typedef struct IvnPostClassificationWitness {
    uint32_t version,stage,destination,r[16],known,cpsr,flags_known;
    uint64_t steps[2],memory[2],cycles[2],compiled[2],now,turns,deadline;
    uint32_t path[2],next_cpu,remaining,quantum[2],pending,event_count;
    uint64_t journal_count,journal_capacity;
} IvnPostClassificationWitness;

/* Owns a complete copy of ACTUAL221, including unused history. bridge.world is
 * explicitly rebound to state.world; its immutable bank/function tables must
 * outlive this object. Zero initialize; release once. No verified-flag authority. */
typedef struct IvnPostClassificationInput {
    IvnStateCopy state;
    IvnArmBridge bridge;
    IvnPostClassificationWitness witness;
} IvnPostClassificationInput;

IvnResult ivn_post_classification_profile(const IvnPostClassificationPackage *);
/* Scoped producer boundary: retains actual219/reference through the EXISTING
 * classification verifier and observational capture. Executes only its two
 * previously reviewed operations. No original authorization is granted here. */
IvnResult ivn_post_classification_produce_input(IvnStateCopy *,IvnArmBridge *,
    const IvnPostClassificationPackage *,IvnPostClassificationInput *);
void ivn_post_classification_input_release(IvnPostClassificationInput *);
/* Read-only observation against a still-live full reference/current bridge.
 * Checks complete output separation before writes and whole preservation after.
 * Never publishes pointers, dispatches, changes limits or repairs knownness. */
IvnResult ivn_post_classification_observe(const IvnStateCopy *,const IvnArmBridge *,
    const IvnPostClassificationInput *,const IvnPostClassificationPackage *,
    IvnPostClassificationWitness *);
/* Admission preserves actual input and changes only exact target/RX/bank views.
 * No budget extension. Every selected-path/resource/data/mask check precedes
 * native dispatch. Run uses fixed closed-form expected effects/full raw comparison.
 * Callback/common boundary words stay fn-null. Failure after dispatch is terminal. */
IvnResult ivn_post_classification_admit(IvnStateCopy *,IvnArmBridge *,
    const IvnPostClassificationPackage *,const IvnPostClassificationInput *);
IvnResult ivn_post_classification_run(IvnStateCopy *,IvnArmBridge *,
    const IvnPostClassificationPackage *,const IvnPostClassificationInput *,
    IvnPostClassificationWitness *);
#endif
