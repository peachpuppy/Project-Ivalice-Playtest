/* Authored sentinel; no original banks are linked into this control. */
#include <stdio.h>
#include <stdlib.h>
static int ivn_clear_batch(int argc,char** argv) {
    (void)argc;(void)argv;fputs("ERROR_BATCH_DISPATCHED\n",stderr);abort();
}
#include "record_clear_entry.inc"
