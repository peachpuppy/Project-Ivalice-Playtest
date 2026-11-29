/* Explicit connected extension; no recovered instructions or private values. */
#ifndef IVALICE_NATIVE_EXMEM_STAGE_H
#define IVALICE_NATIVE_EXMEM_STAGE_H
#include "ivalice_native_segment.h"
#include "ivalice_native_exmem_case.h"

/* Owned copy of ACTUAL state, including all backing and observer storage.
 * Zero-initialize before copy; release exactly once. No bridge/native pointers
 * are copied here. Caller must rebind a copied bridge to the copied world. */
typedef struct IvnStateCopy {
    IvnWorld world;
    IvnEventJournal journal;
    IvnRegion* regions;
    IvnMap* maps;
    IvnTarget* targets;
    uint8_t** allocations;
    uint32_t* sizes;
    size_t count,map_count,target_count,journal_capacity;
    IvnEvent* events;
} IvnStateCopy;
IvnResult ivn_state_copy(IvnStateCopy*,const IvnWorld*,const IvnEventJournal*);
void ivn_state_release(IvnStateCopy*);
IvnResult ivn_state_guards(const IvnStateCopy*);
/* Strict field/byte comparison, including raw unavailable bits inherited from
 * actual state. Such bits are preservation witnesses, never known inputs.
 * Ignores addresses of host backing and inactive event-buffer storage only. */
IvnResult ivn_state_equal(const IvnWorld*,const IvnEventJournal*,const IvnWorld*,const IvnEventJournal*);
/* Checked read-only independence of complete world/observer/backing spans. */
IvnResult ivn_state_separate(const IvnWorld*,const IvnEventJournal*,const IvnWorld*,const IvnEventJournal*);
/* Read-only host-span preflight for immutable caller metadata. Rejects overlap
 * with any world/descriptor/backing/journal byte, including unused capacity.
 * Checks representable ranges, not arbitrary host allocation ownership. */
IvnResult ivn_state_storage_separate(const void*,size_t,const IvnWorld*,const IvnEventJournal*);
/* Complete field comparison including unavailable raw witnesses; ignores C padding. */
int ivn_cpu_state_equal(const IvaliceNativeCpuContext*,const IvaliceNativeCpuContext*);

/* Matrix validation checks exact keys/parameters, not merely record count. */
IvnResult ivn_exmem_stage_matrix(const IvnExmemStageCase*,size_t);
/* Starts at actual PRE-post-sync state. Leaves old ivn_run_segment semantics
 * untouched. 45 held-peer instructions, old checkpoint at141, final stop149.
 * Expected states are read-only data and MUST have independent storage.
 * No rollback after an instruction; discard failed test instances. */
IvnResult ivn_run_exmem_stage(IvnWorld*,const IvnNativeStep[2],void*,IvnEventJournal*,const IvnExmemStageCase*);
#endif
