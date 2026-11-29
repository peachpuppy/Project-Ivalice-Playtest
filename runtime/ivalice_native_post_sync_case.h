/* Private values only through this data ABI; no recovered instructions here. */
#ifndef IVALICE_NATIVE_POST_SYNC_CASE_H
#define IVALICE_NATIVE_POST_SYNC_CASE_H
#include "ivalice_native_protocol_case.h"
#include "ivalice_native_journal.h"
typedef struct IvnPostSyncCase {
    IvnDelaySchedule run;
    IvnDelayCpu start[2],producer[2];
    uint64_t start_time,start_turns,start_steps[2],start_memory[2],start_delay,start_history;
    uint32_t stop_pc,max_ticks,shared_physical,shared_width,shared_value,consumer_pc,consumer_reg;
    const IvnDelayPatch* producer_patches;unsigned producer_patch_count;
    const IvnDelayRetirement *producer_seals,*seals;unsigned producer_seal_count,seal_count;
    IvnPortDelayPending pending;uint64_t deadline,entered_at;
} IvnPostSyncCase;
extern const IvnPostSyncCase ivn_post_sync_cases[];
extern const unsigned ivn_post_sync_case_count;
void ivn_post_sync_continue(IvnWorld*,IvnArmBridge*,unsigned,unsigned,unsigned,IvnEventJournal*);
#endif
