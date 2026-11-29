/* Authored real-entry suite; no original bank or private input is linked. */
#define main authored_record_clear_checks
#include "native_record_clear_test.c"
#undef main
static int ivn_clear_batch(int argc,char** argv) {
    (void)argv;
    if(argc!=1)return 2;
    int result=authored_record_clear_checks();
    if(!result)puts("AUTHORED_CLEAR_GATE_ENABLED_PASS batches=1");
    return result;
}
#include "record_clear_entry.inc"
