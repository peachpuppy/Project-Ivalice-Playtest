/* Shared by the private prepared package and an authored refusal control.
 * Linking the batch address retains/resolves its code without invoking it. */
#ifndef IVNC_APPROVED_RUN
#define IVNC_APPROVED_RUN 0
#endif
#include <string.h>
#if IVNC_APPROVED_RUN && !defined(IVNC_ENTRY_TOKEN)
#error "A gate-enabled image requires its exact manifest token"
#endif
static int (*volatile ivnc_linked_batch)(int,char**)=ivn_clear_batch;
int main(int argc,char** argv) {
#if IVNC_APPROVED_RUN
    if(argc!=3 || strcmp(argv[1],"--reviewed-record-clear-batch") || strcmp(argv[2],IVNC_ENTRY_TOKEN)) {
        fputs("RECORD_CLEAR_ENTRY_REFUSED manifest-token\n",stderr);return 86;
    }
    /* The checked bootstrap consumes its historical no-argument interface. */
    return ivnc_linked_batch(1,argv);
#else
    (void)argc;(void)argv;
    if(!ivnc_linked_batch)return 2;
    fputs("RECORD_CLEAR_PREPARED_NOTRUN gate=disabled\n",stderr);
    return 86;
#endif
}
