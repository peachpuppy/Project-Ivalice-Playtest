/* Authored sentinel only. No runtime, translated bank or private input links. */
#include <stdio.h>
#include <stdlib.h>
static int ivn_status_return_batch(int argc,char** argv) {
    (void)argv;
#if IVNS_APPROVED_RUN
    if(argc!=1)return 2;
    puts("AUTHORED_STATUS_RETURN_GATE_PASS batches=1");return 0;
#else
    (void)argc;fputs("ERROR_STATUS_BATCH_DISPATCHED\n",stderr);abort();
#endif
}
#include "status_return_entry.inc"
