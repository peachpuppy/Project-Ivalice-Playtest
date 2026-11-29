#ifndef IVALICE_NATIVE_RESULT_CLASSIFICATION_H
#define IVALICE_NATIVE_RESULT_CLASSIFICATION_H
#include "result_classification.h"

typedef struct IvnResultClassificationPackage {
    const IvnResultClassificationProfile *profile;
    const IvnTarget *origin_targets;
    size_t origin_count;
    const IvnArmBank *producer_bank; /* Immutable TWO-bank witness, never b->bank. */
    IvnArmBank bank[2];
} IvnResultClassificationPackage;

/* All package/profile/function/source/compiler identities are externally trusted.
 * Called only on a fresh, still-live verified actual219 producer result. Does not
 * prove that provenance. Read-only dry checks precede exact target-union/code-RX
 * admission. Admission changes precede the independent execution-start witness.
 * No instruction dispatch, original authorization or guessed input is supplied.
 */
IvnResult ivn_result_classification_admit(IvnStateCopy *, IvnArmBridge *,
    const IvnResultClassificationPackage *);
/* Fixed closed-form endpoint, never opcode evaluation. Requires distinct valid
 * complete copies of the admitted INPUT H, including unused journal capacity.
 * The known result comes ONLY from unchanged H.R0. No expected value/outcome API.
 */
IvnResult ivn_result_classification_expected(const IvnStateCopy *, IvnStateCopy *,
    const IvnResultClassificationPackage *);
/* Exactly two counted CPU0 callbacks; both successor PCs reject before bridge
 * entry. Full raw state plus independent cycle/count/path comparisons. Modeled
 * class0 costs1+1, not physical hardware timing. A post-dispatch failure is
 * terminal: no rollback, retry or peer execution. Original callers need their
 * separate immutable image/admission/owner gate; this API grants no RUN authority.
 */
IvnResult ivn_result_classification_run(IvnStateCopy *, IvnArmBridge *,
    const IvnResultClassificationPackage *);
#endif
