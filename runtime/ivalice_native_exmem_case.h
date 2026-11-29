/* Read-only case data ABI. No instructions, expectations or values recovered
 * from a game are stored here. Versioned independently of the old141 cases. */
#ifndef IVALICE_NATIVE_EXMEM_CASE_H
#define IVALICE_NATIVE_EXMEM_CASE_H
#include "ivalice_native_journal.h"
#define IVN_EXMEM_STAGE_V1 1u
typedef struct IvnExmemStageCase {
    uint32_t version,case_index,first,quantum,fixture;
    uint32_t checkpoint_pc,stop_pc,words[8];
    IvaliceExmemParameters parameters;
    const IvnWorld *before,*after;
    const IvnEventJournal *before_history,*after_history;
} IvnExmemStageCase;
#endif
