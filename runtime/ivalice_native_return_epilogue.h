/* Fixed value-copy/stack-return continuation; no evaluator or state serializer. */
#ifndef IVALICE_NATIVE_RETURN_EPILOGUE_H
#define IVALICE_NATIVE_RETURN_EPILOGUE_H
#include "ivalice_native_post_classification.h"

typedef struct IvnReturnEpilogueProfile {
    uint32_t version,pc[2],word[2],stop,stop_word,result_register,restore_mask;
    uint32_t call_pc,call_word,prologue_pc,prologue_word;
    void (*function[2])(void);
    unsigned (*compiled_cpu[2])(void);
} IvnReturnEpilogueProfile;

typedef struct IvnReturnEpiloguePackage {
    const IvnReturnEpilogueProfile *profile;
    const IvnPostClassificationPackage *producer;
    const IvnTarget *origin_targets;size_t origin_count;
    IvnArmBank bank[2];
} IvnReturnEpiloguePackage;

/* Created only by the scoped producer, never from a witness/expected world or
 * caller-supplied verified flag. Owns ACTUAL234, its live reference/current
 * bridge, and any actual/expected continuation owners. Release exactly once. */
typedef struct IvnReturnEpilogueInput IvnReturnEpilogueInput;

/* Private diagnostic scalars, not a restorable world or admission authority.
 * Opaque saved words are recorded as0 and cannot be consumed as known values. */
typedef struct IvnReturnEpilogueWitness {
    IvnPostClassificationWitness scalar;
    uint32_t depth,frame_cpu,frame_tag,frame_mode,frame_sp;
    uint32_t saved_words[8],known_words,opaque_registers;
} IvnReturnEpilogueWitness;

IvnResult ivn_return_epilogue_profile(const IvnReturnEpiloguePackage *);
/* Starts at the same actual219/current classification producer boundary. Runs
 * only the existing two-site classification and13-step verified post path.
 * The original private harness must establish that live prefix in this process.
 * Trusted native callers keep every package/bank metadata object live and
 * immutable throughout construction, observation and execution, as for prior
 * producers. Host-range checks are not memory locking or an OS sandbox.
 * No executable or external process is launched by this library. */
IvnResult ivn_return_epilogue_produce_input(IvnStateCopy *,IvnArmBridge *,
    const IvnReturnEpiloguePackage *,IvnReturnEpilogueInput **);
void ivn_return_epilogue_input_release(IvnReturnEpilogueInput *);
IvnResult ivn_return_epilogue_observe(const IvnReturnEpilogueInput *,
    const IvnReturnEpiloguePackage *,IvnReturnEpilogueWitness *);
/* All input/target/stack/resource/ownership gates precede the first new callback.
 * Exactly two native operations,8 loads and one typed return; failure after
 * dispatch is terminal. Actual output remains owned until input release. */
IvnResult ivn_return_epilogue_run(IvnReturnEpilogueInput *,
    const IvnReturnEpiloguePackage *,IvnReturnEpilogueWitness *);
/* Read-only in-process inspection for full authored verification/later scoped
 * producers. These views do not create authority and must not outlive input. */
const IvnStateCopy *ivn_return_epilogue_actual(const IvnReturnEpilogueInput *);
const IvnArmBridge *ivn_return_epilogue_bridge(const IvnReturnEpilogueInput *);
/* Read-only host-storage denial check for a later scoped owner. Includes this
 * handle, every predecessor/input/reference/actual/expected allocation and all
 * retained package metadata. No pointers or copied verified flag are exported.
 * A passing span check is not provenance or authority for actual236: the child
 * must own a successful run==DONE transition and full parent observation.
 * Reject zero/overflowing/overlapping spans; never change or repair the parent. */
IvnResult ivn_return_epilogue_storage_separate(const IvnReturnEpilogueInput *,
    const IvnReturnEpiloguePackage *,const void *,size_t);
#endif
