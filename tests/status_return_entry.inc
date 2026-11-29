/* Linking resolves the complete batch without invoking original code. */
#ifndef IVNS_APPROVED_RUN
#define IVNS_APPROVED_RUN 0
#endif
#include <string.h>
#if IVNS_APPROVED_RUN && !defined(IVNS_ENTRY_TOKEN)
#error "A run-ready image requires its exact status-return manifest token"
#endif
static int (*volatile ivns_linked_batch)(int,char**)=ivn_status_return_batch;
int main(int argc,char** argv) {
#if IVNS_APPROVED_RUN
    if(argc!=3 || strcmp(argv[1],"--reviewed-status-return-batch") || strcmp(argv[2],IVNS_ENTRY_TOKEN)) {
        fputs("STATUS_RETURN_ENTRY_REFUSED manifest-token\n",stderr);return 86;
    }
    return ivns_linked_batch(1,argv);
#else
    (void)argc;(void)argv;
    if(!ivns_linked_batch)return 2;
    fputs("STATUS_RETURN_PREPARED_NOTRUN gate=disabled\n",stderr);return 86;
#endif
}
