/* Private experiment data ABI; public declarations contain no recovered data. */
#ifndef IVALICE_NATIVE_SYNC_CASE_H
#define IVALICE_NATIVE_SYNC_CASE_H
#include "ivalice_native_arm_bridge.h"
typedef struct IvnSyncExpectedCpu {
    uint32_t r[16],known,cpsr,depth;IvnFrame frames[8];
    uint64_t steps,memory_ops;uint32_t path_hash;
} IvnSyncExpectedCpu;
typedef struct IvnSyncCase {
    IvaliceNativeCpuContext peer_entry;
    uint32_t handoff,peer_stop,host_stop;
    const char *seed_bytes,*seed_state,*handoff_bytes,*handoff_state,*final_bytes,*final_state;
    IvnSyncExpectedCpu handoff_cpu,peer_final,host_final[2];
    IvaliceIpcState final_ipc[2];
    const IvnEvent* events[2];uint32_t event_counts[2];
} IvnSyncCase;
extern const IvnRegion ivn_sync_region_specs[];
extern const unsigned ivn_sync_region_count;
extern const IvnMap ivn_sync_maps[];
extern const unsigned ivn_sync_map_count;
extern const IvnTarget ivn_sync_targets[];
extern const unsigned ivn_sync_target_count;
extern const IvnSyncCase ivn_sync_cases[];
extern const unsigned ivn_sync_case_count;
void ivn_sync_banks(IvnArmBridge*);
#endif
