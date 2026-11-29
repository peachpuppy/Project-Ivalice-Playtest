/* Focused invented-data coverage for the additive read-only parent span API.
 * Test-only visibility of the opaque layout proves coverage of HIDDEN owners;
 * the production API never exposes these pointers or a verified flag. */
#include "../runtime/ivalice_native_return_epilogue.c"
#define event_equal fixture_event_equal
#define main prior_fixture_main_not_run
#include "return_epilogue_test.c"
#undef main
#undef event_equal

static unsigned storage_denials;
static void denied(IvnReturnEpilogueInput *h,const void *base,size_t size)
{
    unsigned calls=new_callbacks;
    check(ivn_return_epilogue_storage_separate(h,&f.package,base,size)!=IVN_OK);
    check(new_callbacks==calls);
    ++storage_denials;
}
int main(void)
{
    setup(0,4,3);
    IvnStateCopy a={0};IvnArmBridge b;IvnReturnEpilogueInput *h=NULL;
    IvnReturnEpilogueWitness observed;
    unsigned char outside[32]={0};
    start(&a,&b,&h);
    denied(h,outside,sizeof(outside)); /* phase0 actual234 is not completed236 */
    check(ivn_return_epilogue_run(h,&f.package,&observed)==IVN_DONE);
    ok(ivn_return_epilogue_storage_separate(h,&f.package,outside,sizeof(outside)));
    IvnReturnEpilogueInput header;memcpy(&header,h,sizeof(header));
    IvnStateCopy copies[5]={{0}};
    IvnStateCopy *owners[5]={&h->predecessor.state,&h->input,&h->reference,&h->actual,&h->expected};
    for(unsigned i=0;i<5;++i)ok(clone(copies+i,owners[i]));
    denied(h,NULL,1);denied(h,outside,0);
    denied(h,(const void *)(uintptr_t)(UINTPTR_MAX-3u),8);
    denied(h,h,sizeof(*h));
    for(unsigned i=0;i<5;++i){IvnStateCopy *s=owners[i];
        denied(h,s,sizeof(*s));
        denied(h,s->regions,s->count*sizeof(*s->regions));
        denied(h,s->maps,s->map_count*sizeof(*s->maps));
        denied(h,s->targets,s->target_count*sizeof(*s->targets));
        denied(h,s->events,s->journal_capacity*sizeof(*s->events));
        denied(h,s->allocations,s->count*3*sizeof(*s->allocations));
        denied(h,s->sizes,s->count*sizeof(*s->sizes));
        for(size_t k=0;k<s->count*3;++k){
            denied(h,s->allocations[k],1); /* leading guard */
            denied(h,s->allocations[k]+16,1); /* owned content */
            denied(h,s->allocations[k]+16+s->sizes[k/3],1); /* trailing guard */
        }
    }
    MetadataSpan spans[32];unsigned n=0;ok(metadata(&f.package,spans,&n));
    for(unsigned i=0;i<n;++i)denied(h,spans[i].base,spans[i].size);
    unsigned phase=h->phase;h->phase=1;denied(h,outside,sizeof(outside));h->phase=phase;
    IvnReturnEpiloguePackage wrong=f.package;
    check(ivn_return_epilogue_storage_separate(h,&wrong,outside,sizeof(outside))==IVN_INVALID);
    check(ivn_return_epilogue_storage_separate(NULL,&f.package,outside,sizeof(outside))==IVN_INVALID);
    check(!memcmp(h,&header,sizeof(header)));
    for(unsigned i=0;i<5;++i){ok(equal(owners[i],copies+i));ivn_state_release(copies+i);}
    ok(ivn_return_epilogue_observe(h,&f.package,&observed));
    check(new_callbacks==2 && ivn_return_epilogue_flat_timing());
    ivn_return_epilogue_input_release(h);ivn_state_release(&a);
    printf("RETURN_STORAGE_PASS owners=5 rejects=%u checks=%u\n",storage_denials,checks);
    return 0;
}
