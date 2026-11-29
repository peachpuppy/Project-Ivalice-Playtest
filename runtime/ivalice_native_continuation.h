/* Explicit, bounded native continuation; no instruction semantics or state seed. */
#ifndef IVALICE_NATIVE_CONTINUATION_H
#define IVALICE_NATIVE_CONTINUATION_H
#include "ivalice_native_exmem_stage.h"
typedef struct IvnContinuationStep {
    uint32_t pc,word,data_ops,events;
} IvnContinuationStep;
typedef struct IvnContinuationSpan {
    uint32_t address,size,permissions,require_known;
} IvnContinuationSpan;
typedef struct IvnContinuationPlan {
    uint32_t version,entry_pc,stop_pc,stop_word;
    const IvnContinuationStep* path;size_t count;
    const IvnContinuationSpan* spans;size_t span_count;
    uint32_t max_steps,max_data,max_ticks,max_turns,max_events;
    const IvnWorld* after;const IvnEventJournal* after_history;
} IvnContinuationPlan;
/* CPU0 only, peer blocked on the existing port delay. Read-only preflight before
 * any dispatch, exact per-step accounting, inherited origin limits unchanged.
 * Only CALL/TAIL/RETURN events allowed. DONE only at the declared reached global
 * stop with the full independently supplied endpoint. Plan/path/span metadata
 * must be disjoint from every actual mutable world/journal/backing range.
 * Expected-state references retain the independent-world checks. Callers and
 * trusted native callbacks keep metadata live/unchanged for the whole call;
 * this is not host-memory locking or an OS sandbox. No original admission. */
IvnResult ivn_run_continuation(IvnWorld*,IvnNativeStep,void*,IvnEventJournal*,const IvnContinuationPlan*);
#endif
