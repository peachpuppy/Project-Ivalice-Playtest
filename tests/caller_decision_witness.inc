/* Private scalar diagnostics only. Complete worlds remain in the scoped verifier. */
#include <stdio.h>
#ifdef IVNCD_ENTRY_TOKEN
#define IVNCD_WITNESS_DISPLAY_TOKEN IVNCD_ENTRY_TOKEN
#else
#define IVNCD_WITNESS_DISPLAY_TOKEN "disabled"
#endif
static void ivncd_print_witness(const IvnCallerDecisionWitness *v,const IvnExmemObservation *e,const char *stage)
{
    const IvnPostClassificationWitness *s=&v->scalar;
    printf("NATIVE_CALLER_DECISION_WITNESS stage=%s manifest=%s case=%u first=%u quantum=%u fixture=%u version=%u destination=%u r=",
        stage,IVNCD_WITNESS_DISPLAY_TOKEN,e->case_index,e->first,e->quantum,e->fixture,s->version,s->destination);
    for(unsigned r=0;r<16;++r)printf("%s%08x",r?",":"",(unsigned)s->r[r]);
    printf(" known=%08x cpsr=%08x flags=%08x",(unsigned)s->known,(unsigned)s->cpsr,(unsigned)s->flags_known);
    printf(" steps=%llu,%llu memory=%llu,%llu cycles=%llu,%llu compiled=%llu,%llu path=%08x,%08x",
        (unsigned long long)s->steps[0],(unsigned long long)s->steps[1],(unsigned long long)s->memory[0],(unsigned long long)s->memory[1],
        (unsigned long long)s->cycles[0],(unsigned long long)s->cycles[1],(unsigned long long)s->compiled[0],(unsigned long long)s->compiled[1],
        (unsigned)s->path[0],(unsigned)s->path[1]);
    printf(" now=%llu turns=%llu deadline=%llu next=%u remaining=%u q=%u,%u pending=%u events=%u journal=%llu,%llu",
        (unsigned long long)s->now,(unsigned long long)s->turns,(unsigned long long)s->deadline,s->next_cpu,s->remaining,
        s->quantum[0],s->quantum[1],s->pending,s->event_count,(unsigned long long)s->journal_count,(unsigned long long)s->journal_capacity);
    printf(" taken=%u depth=%u frame_cpu=%u frame_tag=%08x frame_mode=%u frame_sp=%08x saved=",
        v->taken,v->depth,v->frame_cpu,v->frame_tag,v->frame_mode,v->frame_sp);
    for(unsigned i=0;i<6;++i)printf("%s%08x",i?",":"",v->saved_words[i]);
    printf(" known_words=%08x opaque=%08x\n",v->known_words,v->opaque_registers);
}
