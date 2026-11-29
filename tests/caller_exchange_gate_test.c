/* Authored sentinel only. No runtime, translated bank or private input links. */
#include <stdio.h>
#include <stdlib.h>
static int ivn_caller_exchange_batch(int argc,char** argv) {
    (void)argv;
#if IVNX_APPROVED_RUN
    if(argc!=1)return 2;
    puts("AUTHORED_CALLER_EXCHANGE_GATE_PASS batches=1");return 0;
#else
    (void)argc;fputs("ERROR_CALLER_EXCHANGE_BATCH_DISPATCHED\n",stderr);abort();
#endif
}
#include "caller_exchange_entry.inc"
