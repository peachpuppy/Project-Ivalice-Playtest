/* Fixed CMP-zero/LE outer stack return; native callbacks only, no evaluator. */
#ifndef IVALICE_NATIVE_CALLER_DECISION_H
#define IVALICE_NATIVE_CALLER_DECISION_H
#include "ivalice_native_return_epilogue.h"
#include "status_route_descriptor.h"

/* Bound trusted source/compiled metadata, kept live and immutable by its owner.
 * stop[0] is signed-positive fall-through; stop[1] is authenticated outer return.
 * The five-general-plus-PC mask excludes R0,SP,LR and matches lineage.outer_save.
 * No caller-supplied instruction metadata or predicate result is accepted. */
typedef struct IvnCallerDecisionProfile {
    uint32_t version,pc[2],word[2],stop[2],stop_word[2],restore_mask;
    void (*function[2])(void);
    unsigned (*compiled_cpu[2])(void);
} IvnCallerDecisionProfile;
typedef struct IvnCallerDecisionPackage {
    const IvnCallerDecisionProfile *profile;
    const IvnReturnEpiloguePackage *producer;
    const StatusRouteProfile *lineage;
    const IvnTarget *origin_targets;size_t origin_count;
    IvnArmBank bank[2];
} IvnCallerDecisionPackage;

typedef struct IvnCallerDecisionInput IvnCallerDecisionInput;
/* Private diagnostics only. On the skipped path no stack words are read;
 * saved/known_words/opaque are zero and cannot be used as a frame certificate. */
typedef struct IvnCallerDecisionWitness {
    IvnPostClassificationWitness scalar;
    uint32_t taken,depth,frame_cpu,frame_tag,frame_mode,frame_sp;
    uint32_t saved_words[6],known_words,opaque_registers;
} IvnCallerDecisionWitness;

IvnResult ivn_caller_decision_profile(const IvnCallerDecisionPackage *);
/* Explicitly owns the existing producer handle and run==DONE transition to236.
 * A getter/span query/boolean or saved scalar cannot substitute for this chain.
 * Metadata and every parent owner remain live until this child is released.
 * Starts from the previously admitted same-process actual219/current bridge;
 * executes only the existing classification2/post13/return2 parent operation.
 * This library launches no process and grants no original-run authority. */
IvnResult ivn_caller_decision_produce_input(IvnStateCopy *,IvnArmBridge *,
    const IvnCallerDecisionPackage *,IvnCallerDecisionInput **);
void ivn_caller_decision_input_release(IvnCallerDecisionInput *);
IvnResult ivn_caller_decision_observe(const IvnCallerDecisionInput *,
    const IvnCallerDecisionPackage *,IvnCallerDecisionWitness *);
/* Every selected-path/source/owner/resource gate precedes the comparison.
 * Both instructions retire. Signed<=0 takes6 loads/one typed return/cycles8;
 * positive skips all stack access/frame effects/events and costs2 cycles.
 * Failure after dispatch is terminal. Both successors remain undispatched. */
IvnResult ivn_caller_decision_run(IvnCallerDecisionInput *,
    const IvnCallerDecisionPackage *,IvnCallerDecisionWitness *);
const IvnStateCopy *ivn_caller_decision_actual(const IvnCallerDecisionInput *);
const IvnArmBridge *ivn_caller_decision_bridge(const IvnCallerDecisionInput *);
#endif
