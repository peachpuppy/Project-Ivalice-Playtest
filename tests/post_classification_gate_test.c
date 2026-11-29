/* The only callable batch here is this authored no-guest stub. */
#include <stdio.h>
#include "ivalice_native_post_classification.h"
#include "ivalice_native_exmem_extension.h"
/* Match the real harness: witness declarations precede the guarded entry. */
#include "post_classification_witness.inc"
static int ivn_post_classification_batch(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) return 2;
    IvnPostClassificationWitness s={0};IvnExmemObservation e={0};
    s.version=1;s.destination=6;s.known=0xffff;s.cpsr=0x400000df;s.flags_known=0xc0000000;
    s.pending=1;s.quantum[0]=s.quantum[1]=e.quantum=4;s.journal_capacity=512;
    ivnp_print_witness(&s,&e,"input");
    puts("AUTHORED_POST_CLASSIFICATION_GATE_STUB"); return 0;
}
#include "post_classification_entry.inc"
