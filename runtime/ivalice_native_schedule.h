/* Counted compiled-step scheduling; no CPU instruction or BIOS implementation. */
#ifndef IVALICE_NATIVE_SCHEDULE_H
#define IVALICE_NATIVE_SCHEDULE_H
#include "ivalice_native_context.h"
/* A successful callback retires exactly one instruction and increments only its
 * own CPU step counter. Clock/turn updates belong to this scheduler. Failure is
 * terminal; callbacks are trusted native code, not a transactional sandbox. */
IvnResult ivn_run_counted(IvnWorld*,const IvnNativeStep[2],void*);
/* Explicit global-stop variant. Observe a known, runnable CPU at the declared
 * PC before another dispatch, idle advance or requirement for another slot.
 * Normal retired-instruction clock/turn charging remains unchanged. DONE is
 * reserved for this observer; callbacks cannot claim it. The caller must check
 * exact retirement counts, full endpoint and pending-service requirements. */
IvnResult ivn_run_counted_to_stop(IvnWorld*,const IvnNativeStep[2],void*,unsigned,uint32_t);
#endif
