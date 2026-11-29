/* Data-only original/authored extension observations. No game values here. */
#ifndef IVALICE_NATIVE_EXMEM_EXTENSION_H
#define IVALICE_NATIVE_EXMEM_EXTENSION_H
#include "ivalice_native_exmem_stage.h"
#include "ivalice_native_post_sync_case.h"
typedef struct IvnExmemObservation {
    uint32_t case_index,first,quantum,fixture,checkpoint_pc,stop_pc,words[8];
    IvaliceExmemParameters parameters;
    IvnDelayCpu cpu0_after;
    uint64_t before_time,before_turns,after_time,after_turns;
    uint64_t before_steps[2],before_memory[2],after_steps[2],after_memory[2];
    uint64_t history_before,history_after,deadline;
    uint32_t before_next,before_remaining,after_next,after_remaining;
    IvnEvent io[4];
} IvnExmemObservation;
/* Fork ACTUAL checked return state for precisely four model fixtures. Expected
 * views are comparison-only. Limits are established once at this approved
 * post-sync origin; never renewed at141. Parent/backing/history stay unchanged
 * after the origin is established. Failure is terminal, not rollback/recovery. */
IvnResult ivn_exmem_extend_actual(IvnWorld*,IvnArmBridge*,IvnEventJournal*,
    const IvnPostSyncCase*,const IvnExmemObservation*,size_t,unsigned original_log);
/* Explicit opt-in only, after every existing149 assertion and guard passes.
 * Receives the still-owned ACTUAL fixture, bridge and complete lifetime history.
 * Return OK only after the continuation's own independent endpoint checks.
 * Legacy API above never invokes a hook. No state seed/budget reset is supplied. */
typedef IvnResult (*IvnExmemContinuation)(IvnStateCopy*,IvnArmBridge*,const IvnExmemObservation*,void*);
IvnResult ivn_exmem_extend_with_continuation(IvnWorld*,IvnArmBridge*,IvnEventJournal*,
    const IvnPostSyncCase*,const IvnExmemObservation*,size_t,unsigned,
    IvnExmemContinuation,void*);
#endif
