/* Fixed six-site caller/exchange/return continuation, never an evaluator. */
#ifndef IVALICE_NATIVE_CALLER_EXCHANGE_H
#define IVALICE_NATIVE_CALLER_EXCHANGE_H
#include "ixg6_preflight_proposal.h"
typedef struct IvnCallerExchangePackage {
    const Ixg6ProfileProposal *profile;
    Ixg6OriginTargetsProposal origin;
    IvnArmBank bank[2];
} IvnCallerExchangePackage;
/* Independently authenticated package and still-live accepted213 are required.
 * Admission changes only the exact target union and seven code permission words.
 * No native site executes. Read-only dry validation precedes actual changes. */
IvnResult ivn_caller_exchange_admit(IvnStateCopy*,IvnArmBridge*,const IvnCallerExchangePackage*);
/* Reserved is an independently owned, complete raw copy of H. Witness must be
 * captured from unchanged H by the guard; it is not a user-supplied expectation.
 * Materializes only the closed-form six-site result, without reading guest W. */
IvnResult ivn_caller_exchange_expected(const IvnStateCopy*,IvnStateCopy*,
    const IvnCallerExchangePackage*,const Ixg6InputWitnessProposal*);
/* Fresh capture, exact6/2/2, full raw-state comparison. A post-dispatch failure
 * is terminal; discard the instance. No rollback, native retry or CPU1 entry. */
IvnResult ivn_caller_exchange_run(IvnStateCopy*,IvnArmBridge*,const IvnCallerExchangePackage*);
#endif
