/* Source-bound closed-form observer, never a guest instruction evaluator. */
#ifndef IVALICE_NATIVE_RECORD_CLEAR_H
#define IVALICE_NATIVE_RECORD_CLEAR_H
#include "ivalice_native_continuation.h"
#include "ivalice_native_arm_bridge.h"

enum { IVNC_INPUT=0, IVNC_CONSTANT=1, IVNC_STACK=2 };
typedef struct IvnClearValue { uint32_t kind,reg,value; } IvnClearValue;
typedef struct IvnClearPoint {
    uint32_t retired,data,depth,frames,entry_flags,cpsr;
    IvnClearValue r[16];
} IvnClearPoint;
typedef struct IvnClearEntry {
    uint32_t r[16],cpsr,flags_known,next,remaining;
    uint64_t now,turns,steps[2],memory[2],history,deadline;
    uint64_t time_limit,turn_limit,step_limit[2],memory_limit[2],delay_limit[2];
} IvnClearEntry;
typedef struct IvnClearSpec {
    uint32_t version,case_index,first,quantum,fixture,count;
    uint32_t stop_pc,stop_word,literal_address,literal_word;
    uint32_t guard_address,identifier_reg,callback_reg,saved[6];
    IvnClearValue saved_words[6]; /* Values at SAVE, after veneer definitions. */
    struct { uint32_t address,width; } stores[2];
    IvnClearEntry entry;
    IvnContinuationStep path[64];
    IvnEvent events[7]; /* time is a precharge retirement offset, not host time. */
    IvnClearPoint points[6];
    uint32_t max_steps,max_data,max_ticks,max_turns,max_events;
    const IvnTarget *old_targets,*new_targets;
    size_t old_target_count,new_target_count;
    size_t site_count[2],edge_count[2];
    char bank_sha256[2][65],site_sha256[2][65];
} IvnClearSpec;
typedef struct IvnClearPrepared {
    IvnStateCopy origin,after;
    IvnContinuationSpan spans[4];
    IvnContinuationPlan plan;
    const IvnClearSpec* spec;
} IvnClearPrepared;

/* No step/dispatch callback is accepted by preflight/admit/prepare. Compiled
 * identity callbacks are trusted metadata functions only, never site functions.
 * Every source-supplied spec/table stays live/immutable and separate from actual
 * mutable storage. Readable host allocation ownership is the trusted caller's
 * responsibility. These APIs do not grant original execution authorization. */
IvnResult ivn_clear_preflight(const IvnStateCopy*,const IvnArmBridge*,const IvnClearSpec*,unsigned admitted);
/* Explicit, separately checked permission/target delta, no instruction charge.
 * Failure after a successful delta is terminal; do not reuse failed fixtures. */
IvnResult ivn_clear_admit(IvnStateCopy*,IvnArmBridge*,const IvnClearSpec*);
/* Expected-only allocation/materialization from PRE-effect H parameters; never
 * seeds actual state, evaluates opcodes, chooses predicates or reads outcomes. */
IvnResult ivn_clear_prepare(const IvnStateCopy*,const IvnArmBridge*,const IvnClearSpec*,IvnClearPrepared*);
void ivn_clear_release(IvnClearPrepared*);
/* Only this API dispatches its explicitly supplied native callback. */
IvnResult ivn_clear_run(IvnStateCopy*,IvnArmBridge*,const IvnClearSpec*,IvnNativeStep,void*);
#endif
