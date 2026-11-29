/* Additional component proof, not a fabricated opaque child or actual236. */
#define CALLER_DECISION_TEST_MAIN prior_caller_test_main_not_run
#include "caller_decision_test.c"

int main(void)
{
    static const uint32_t nonzero[4]={1,0x7fffffff,0x80000000,0xffffffff};
    unsigned rejected_upstream=0,unchanged_parent_seeds=0,skip_stack_components=0,skip_endpoint_components=0;
    for(unsigned i=0;i<4;++i){cd_setup(0,4,0);f.w.cpu[0].r[0]=nonzero[i];
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;
        IvnResult z=cd_start(&a,&b,&h);
        check(z==IVN_UNSUPPORTED && !h && !new_callbacks && !cd_callbacks);
        check(a.world.cpu[0].r[9]==nonzero[i] && (a.world.cpu[0].known&0x200u));
        check(a.world.cpu[0].memory_ops==f.w.cpu[0].memory_ops);
        check(a.world.cpu[0].r[15]==f.post.stop[1]);
        printf("CALLER_REACHABILITY_REJECT case=%u data_added=0 parent_return_callbacks=0 child_callbacks=0\n",i);
        ivn_state_release(&a);++rejected_upstream;
    }
    for(unsigned i=0;i<2;++i){cd_setup(0,4,0);
        if(!i)f.w.cpu[0].r[9]=0x12345678;else cd_stack(6,0x12345678,IVN_KNOWN);
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;IvnCallerDecisionWitness observed;
        ok(cd_start(&a,&b,&h));ok(ivn_caller_decision_observe(h,&cd_package,&observed));
        check(observed.scalar.r[0]==0 && observed.taken && new_callbacks==2 && !cd_callbacks);
        if(i)check(observed.scalar.r[9]==0x12345678);
        /* Successful parent is observed as-is, then released. No child run and
         * no verified output/register/control modification is used here. */
        ivn_caller_decision_input_release(h);ivn_state_release(&a);++unchanged_parent_seeds;
    }
    cd_setup(0,4,0);
    for(unsigned value=0;value<2;++value)for(unsigned variant=0;variant<8;++variant){
        /* A deliberately incomplete LOWER-LEVEL arithmetic/read-only fixture.
         * No IvnCallerDecisionInput, verified flag, factory or native admission. */
        IvnStateCopy component={0},before;StackInput result;
        component.world.cpu[0].r[0]=value?0x7fffffffu:1u;
        component.world.cpu[0].r[13]=variant&1?UINT32_MAX:0x7000u;
        component.world.cpu[0].depth=variant&2?UINT32_MAX:0;
        component.world.cpu[0].frame_limit=0;
        component.world.region_count=variant&4?SIZE_MAX:0;
        component.world.map_count=variant&4?SIZE_MAX:0;
        memcpy(&before,&component,sizeof(before));
        ok(stack_input(&component,&cd_package,&result));
        check(!result.taken && !result.known && !result.opaque);
        for(unsigned k=0;k<6;++k)check(!result.word[k]);
        check(!memcmp(&component,&before,sizeof(before)) && !cd_callbacks);
        ++skip_stack_components;
    }
    static const unsigned schedule[10][2]={{1,0},{1,1},{2,0},{2,1},{2,2},{4,0},{4,1},{4,2},{4,3},{4,4}};
    static const unsigned remainder[10]={0,0,0,1,0,2,3,0,1,2};
    for(unsigned value=0;value<2;++value)for(unsigned row=0;row<10;++row){
        IvnStateCopy component={0},after,expected;
        memset(component.world.cpu,0x53,sizeof(component.world.cpu));
        component.world.cpu[0].r[0]=value?0x7fffffffu:1u;
        component.world.cpu[0].r[13]=UINT32_MAX;component.world.cpu[0].depth=0;
        component.world.cpu[0].known=0xa001;component.world.cpu[0].cpsr=0x9000005f;
        component.world.cpu[0].flags_known=IVN_V;component.world.cpu[0].steps=40;component.world.cpu[0].memory_ops=50;
        component.world.now=100;component.world.turns=200;component.world.quantum[0]=schedule[row][0];component.world.quantum[1]=2;component.world.remaining=schedule[row][1];
        component.journal.capacity=component.journal.count=512; /* No event slot required. */
        memcpy(&after,&component,sizeof(after));memcpy(&expected,&component,sizeof(expected));
        expected.world.cpu[0].cpsr=0x2000005f;expected.world.cpu[0].flags_known=IVN_FLAGS;
        expected.world.cpu[0].r[15]=cd_profile.stop[0];expected.world.cpu[0].steps+=2;
        expected.world.now+=2;expected.world.turns+=2;expected.world.next_cpu=0;expected.world.remaining=remainder[row];
        StackInput input={{0},0,0,UINT32_MAX,0};
        endpoint(&after,&component,&cd_package,&input);
        check(!memcmp(&after,&expected,sizeof(after)) && !cd_callbacks);
        ++skip_endpoint_components;
    }
    printf("CALLER_REACHABILITY_PASS upstream_rejected=%u parent_seeds_still_zero=%u skipped_stack_components=%u skipped_endpoint_components=%u full_skipped_producers=0 checks=%u\n",
        rejected_upstream,unchanged_parent_seeds,skip_stack_components,skip_endpoint_components,checks);
    return 0;
}
