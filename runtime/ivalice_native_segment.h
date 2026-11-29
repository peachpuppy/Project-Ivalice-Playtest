/* Explicit cooperative prefix and selected-CPU pre-dispatch stop. No semantics. */
#ifndef IVALICE_NATIVE_SEGMENT_H
#define IVALICE_NATIVE_SEGMENT_H
#include "ivalice_native_schedule.h"
typedef struct IvnNativeSegment {
    uint32_t prefix_cpu,prefix_steps,first,quantum,stop_cpu,stop_pc;
} IvnNativeSegment;
/* Uses existing world budgets. Prefix holds the peer without changing its flags;
 * then counted scheduling resumes. DONE means selected stop PC was intercepted,
 * not that either CPU returned/halted or a pending service finished. The caller
 * must drain final events and check the complete expected endpoint. */
IvnResult ivn_run_segment(IvnWorld*,const IvnNativeStep[2],void*,const IvnNativeSegment*);
/* New explicit opt-in global-stop ordering, including exact final budgets.
 * Same prefix/entry rules; legacy function above keeps its selected-stop order. */
IvnResult ivn_run_segment_to_stop(IvnWorld*,const IvnNativeStep[2],void*,const IvnNativeSegment*);
#endif
