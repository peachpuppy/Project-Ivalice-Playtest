/* Distinct authored values exercise every scalar formatter; no guest dispatch. */
#include "ivalice_native_post_classification.h"
#include "ivalice_native_exmem_extension.h"
#include "post_classification_witness.inc"
int main(void)
{
    IvnPostClassificationWitness s={0};IvnExmemObservation e={0};
    e.case_index=1;e.first=1;e.quantum=4;e.fixture=3;
    s.version=1;s.destination=6;for(unsigned i=0;i<16;++i)s.r[i]=0x12340000u+i;
    s.known=0xefff;s.cpsr=0xa00000df;s.flags_known=0xc0000000;
    s.steps[0]=UINT64_C(12345678901);s.steps[1]=UINT64_C(22345678901);
    s.memory[0]=31;s.memory[1]=32;s.cycles[0]=41;s.cycles[1]=42;
    s.compiled[0]=51;s.compiled[1]=52;s.path[0]=0x87654321;s.path[1]=0xfedcba98;
    s.now=61;s.turns=62;s.deadline=100;s.next_cpu=0;s.remaining=2;s.quantum[0]=4;s.quantum[1]=8;
    s.pending=1;s.journal_count=71;s.journal_capacity=512;
    ivnp_print_witness(&s,&e,"input");s.stage=1;ivnp_print_witness(&s,&e,"exit");return 0;
}
