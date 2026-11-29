/* Fixed authored proof fixture, not an original-code admission API. */
#ifndef STATUS_ROUTE_CONTRACT_H
#define STATUS_ROUTE_CONTRACT_H
#include "ivalice_native_exmem_stage.h"
#include "ivalice_native_arm_bridge.h"
#define STATUS_ROUTE_COUNT 23u
#define STATUS_ROUTE_STOP 0x500cu
typedef struct StatusRouteRecord {
    uint32_t pc,word,reads,writes,flags,kind,registers,owner;
} StatusRouteRecord;
extern const StatusRouteRecord status_route_records[STATUS_ROUTE_COUNT];
extern const uint32_t status_route_next[STATUS_ROUTE_COUNT];
void (*status_route_function(uint32_t owner))(void);
IvnResult status_route_preflight(const IvnStateCopy*,const IvnArmBridge*,uint32_t effective_mask);
/* Closed-form authored oracle from independent origin storage; no op dispatch. */
IvnResult status_route_expected(const IvnStateCopy*,IvnStateCopy*);
IvnResult status_route_run(IvnStateCopy*,IvnArmBridge*,const IvnStateCopy*,uint32_t effective_mask);
#endif
