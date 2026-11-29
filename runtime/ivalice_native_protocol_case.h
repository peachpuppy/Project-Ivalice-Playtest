/* Data interface only; recovered locations and expectations remain private. */
#ifndef IVALICE_NATIVE_PROTOCOL_CASE_H
#define IVALICE_NATIVE_PROTOCOL_CASE_H
#include "ivalice_native_delay_case.h"
extern const IvnDelaySchedule ivn_protocol_schedules[];
extern const unsigned ivn_protocol_schedule_count;
extern const IvnDelayCpu ivn_protocol_starts[2][2];
extern const unsigned ivn_protocol_prefix_events[2];
extern const uint64_t ivn_protocol_delay_budget;
extern const IvnDelayRetirement ivn_protocol_seals[];
extern const unsigned ivn_protocol_seal_count;
void ivn_protocol_continue(IvnWorld*,IvnArmBridge*,unsigned);
#endif
