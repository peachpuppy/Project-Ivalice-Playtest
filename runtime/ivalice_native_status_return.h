/* Fixed source-shaped continuation; generated package supplies no evaluator. */
#ifndef IVALICE_NATIVE_STATUS_RETURN_H
#define IVALICE_NATIVE_STATUS_RETURN_H
#include "status_route_descriptor.h"

typedef struct IvnStatusReturnPackage {
    const StatusRouteProfile* profile;
    StatusRouteOriginTargets origin;
    IvnArmBank bank[2];
} IvnStatusReturnPackage;
/* Package/profile/functions/source/emission must be independently bound before
 * use. This API cannot authenticate arbitrary pointers or grant RUN authority.
 * Admission preserves all world fields except an exact target union and the
 * verified route/return-site permission bytes. No guest instruction executes.
 * actual is an owned copy of the accepted188 producer state, never a template.
 */
IvnResult ivn_status_return_admit(IvnStateCopy*,IvnArmBridge*,const IvnStatusReturnPackage*);
/* Closed-form source oracle from unchanged admitted H; no opcode evaluation. */
IvnResult ivn_status_return_expected(const IvnStateCopy*,IvnStateCopy*,const IvnStatusReturnPackage*);
/* Rechecks read-only gate; full state/raw witnesses/bridge counts after25.
 * Any failure after dispatch is terminal. No rollback/recovery/native retry. */
IvnResult ivn_status_return_run(IvnStateCopy*,IvnArmBridge*,const IvnStatusReturnPackage*);
#endif
