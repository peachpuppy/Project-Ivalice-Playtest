/* Linking resolves the complete batch without invoking original code. */
#ifndef IVNX_APPROVED_RUN
#define IVNX_APPROVED_RUN 0
#endif
#include <string.h>
#if IVNX_APPROVED_RUN && !defined(IVNX_ENTRY_TOKEN)
#error "A run-ready image requires its exact caller-exchange manifest token"
#endif
static int (*volatile ivnx_linked_batch)(int,char**)=ivn_caller_exchange_batch;
int main(int argc,char** argv) {
#if IVNX_APPROVED_RUN
    if(argc!=3 || strcmp(argv[1],"--reviewed-caller-exchange-batch") || strcmp(argv[2],IVNX_ENTRY_TOKEN)) {
        fputs("CALLER_EXCHANGE_ENTRY_REFUSED manifest-token\n",stderr);return 86;
    }
    return ivnx_linked_batch(1,argv);
#else
    (void)argc;(void)argv;
    if(!ivnx_linked_batch)return 2;
    fputs("CALLER_EXCHANGE_PREPARED_NOTRUN gate=disabled\n",stderr);return 86;
#endif
}
