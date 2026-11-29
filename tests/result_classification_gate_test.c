/* The only callable batch here is this authored no-guest stub. */
#include <stdio.h>
static int ivn_result_classification_batch(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) return 2;
    puts("AUTHORED_CLASSIFICATION_GATE_STUB"); return 0;
}
#include "result_classification_entry.inc"
