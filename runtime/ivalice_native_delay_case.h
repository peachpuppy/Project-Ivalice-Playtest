/* Data ABI only. Recovered state/addresses/expectations live in private cases. */
#ifndef IVALICE_NATIVE_DELAY_CASE_H
#define IVALICE_NATIVE_DELAY_CASE_H
#include "ivalice_native_sync_case.h"
typedef struct IvnDelayCpu {
    uint32_t r[16],known,cpsr,flags_known,depth;IvnFrame frames[8];
    uint64_t steps,memory_ops;
} IvnDelayCpu;
typedef struct IvnDelayRetirement {uint32_t cpu,pc;} IvnDelayRetirement;
typedef struct IvnDelayPatch {uint32_t offset,width,value,state;} IvnDelayPatch;
typedef struct IvnDelayCheckpoint {uint32_t kind;uint64_t time;IvnDelayCpu cpu[2];} IvnDelayCheckpoint;
typedef struct IvnDelaySchedule {
    uint32_t case_index,first,quantum;uint64_t time;
    IvnDelayCpu cpu[2];IvaliceIpcState ipc;
    const IvnEvent* events;uint32_t event_count;
    const IvnDelayRetirement* retired;uint32_t retired_count;
    const IvnDelayPatch* patches;uint32_t patch_count;
    const IvnDelayCheckpoint* checkpoints;uint32_t checkpoint_count;
} IvnDelaySchedule;
extern const IvnDelaySchedule ivn_delay_schedules[];
extern const unsigned ivn_delay_schedule_count;
extern const IvnPortDelaySite ivn_delay_site;
extern const uint64_t ivn_delay_limit;
extern const char ivn_delay_bank_sha256[],ivn_delay_site_sha256[];
void ivn_delay_banks(IvnArmBridge*);
void ivn_delay_continue(IvnWorld*,IvnArmBridge*,unsigned);
#endif
