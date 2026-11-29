/* Reuses the frozen synthetic fixture only; no original input or executable. */
#define main classification_prior_fixture_main
#include "authored_result_classification_test.c"
#undef main
#include "ivalice_native_result_classification.h"

static void full_clone(IvnStateCopy *out, const IvnStateCopy *in)
{
    check(in->journal.capacity==in->journal_capacity && in->journal_capacity<=65536 &&
        in->journal_capacity<=SIZE_MAX/sizeof(IvnEvent));
    ok(ivn_state_copy(out, &in->world, &in->journal));
    memcpy(out->events, in->events, in->journal_capacity * sizeof(IvnEvent));
}
static void preserved(const IvnStateCopy *a, const IvnStateCopy *b)
{
    ok(ivn_state_equal(&a->world,&a->journal,&b->world,&b->journal));
    check(!memcmp(a->events,b->events,a->journal.capacity*sizeof(IvnEvent)));
    check(!memcmp(a->world.events,b->world.events,sizeof(a->world.events)));
}

/* Raw witness: normalize only deep-copy host addresses. Include unused event
 * slots, unavailable CPU/frame bits, descriptor bytes and every backing byte. */
static int raw_equal(const IvnStateCopy *a, const IvnStateCopy *b)
{
    if(a->count!=b->count || a->map_count!=b->map_count || a->target_count!=b->target_count ||
       a->journal_capacity!=b->journal_capacity || a->journal.capacity!=b->journal.capacity ||
       a->journal.count!=b->journal.count)return 0;
    IvnWorld x=a->world,y=b->world;
    x.regions=y.regions=NULL;x.maps=y.maps=NULL;x.targets=y.targets=NULL;
    if(memcmp(&x,&y,sizeof(x)) || memcmp(a->maps,b->maps,a->map_count*sizeof(IvnMap)) ||
       memcmp(a->targets,b->targets,a->target_count*sizeof(IvnTarget)) ||
       memcmp(a->events,b->events,a->journal_capacity*sizeof(IvnEvent)))return 0;
    for(size_t i=0;i<a->count;++i) {
        IvnRegion r=a->regions[i],s=b->regions[i];
        r.bytes=s.bytes=NULL;r.state=s.state=NULL;r.permissions=s.permissions=NULL;
        if(a->sizes[i]!=b->sizes[i] || memcmp(&r,&s,sizeof(r)) ||
           memcmp(a->regions[i].bytes,b->regions[i].bytes,r.size) ||
           memcmp(a->regions[i].state,b->regions[i].state,r.size) ||
           memcmp(a->regions[i].permissions,b->regions[i].permissions,r.size))return 0;
    }
    return 1;
}

static int admission_matches(const IvnStateCopy *actual, const IvnArmBridge *bridge,
    const IvnStateCopy *before, const IvnArmBridge *old_bridge,
    const IvnResultClassificationPackage *package)
{
    IvnStateCopy allowed={0};full_clone(&allowed,before);
    /* Independent fixture-specific expected union and physical permission
     * spans, derived before admission; do not reuse its target/sealing helpers. */
    const IvnTarget targets[6]={{0,0x1000,0,31},{1,0x6000,1,31},{1,0x6002,1,31},
        {0,0x1004,0,31},{0,0x1008,0,31},{0,0x1040,0,31}};
    free(allowed.targets);allowed.targets=malloc(sizeof(targets));check(allowed.targets!=NULL);
    memcpy(allowed.targets,targets,sizeof(targets));allowed.target_count=allowed.world.target_count=6;
    allowed.world.targets=allowed.targets;
    const unsigned offsets[4]={0,4,8,0x40};
    for(unsigned i=0;i<4;++i)memset(allowed.regions[0].permissions+offsets[i],IVN_R|IVN_X,4);
    IvnArmBridge permitted=*old_bridge;permitted.bank[0]=package->bank[0];permitted.bank[1]=package->bank[1];
    int equal=raw_equal(actual,&allowed) && !memcmp(bridge,&permitted,sizeof(permitted));
    ivn_state_release(&allowed);return equal;
}

static void producer_fixture(IvnArmBank next[2], IvnArmSite witness[3])
{
    next[0]=fixture.bridge.bank[0];next[1]=fixture.bridge.bank[1];
    witness[0]=(IvnArmSite){0x1000,0xe1b06000,0,0,0,IVNA_DATA,0,NULL,0};
    witness[1]=(IvnArmSite){0x6000,0xdf03,0,0,0,IVNA_SERVICE,0,NULL,1};
    witness[2]=(IvnArmSite){0x6002,0x4770,0,0,0,IVNA_RETURN,0,NULL,1};
    fixture.bridge.bank[0]=(IvnArmBank){0,authored_cpu0_static,witness,1,NULL,0};
    fixture.bridge.bank[1]=(IvnArmBank){1,authored_cpu1_static,witness+1,2,NULL,0};
    fixture.world.cpu[0].known|=0x102u;
    fixture.world.cpu[0].r[1]=fixture.world.cpu[0].r[8]=0x1504;
    fixture.maps[2]=(IvnMap){1,0x7800,0x1000,4096,7};fixture.world.map_count=3;
    /* Old fn-null entry remains RX. Only new branch/stops require admission. */
    memset(fixture.permissions+4,IVN_R|IVN_W,8);
    memset(fixture.permissions+0x40,IVN_R|IVN_W,4);
}

int main(void)
{
    unsigned cases = 0, controls = 0, witness_controls = 0;
    for (unsigned row = 0; row < 6; ++row) for (unsigned flags = 0; flags < 16; ++flags) {
        setup(classification_oracle[row][0], flags, flags, flags & 1u, 4, 0, 3);
        /* A smaller synthetic producer bank/target witness: admission adds the
         * new branch/stops, never rebinds the producer's immutable descriptors. */
        IvnArmBank next[2];IvnArmSite witness[3];producer_fixture(next,witness);
        IvnArmBank producer[2] = {fixture.bridge.bank[0],fixture.bridge.bank[1]};
        IvnArmBridge producer_bridge=fixture.bridge;
        fixture.targets[1] = fixture.targets[4]; fixture.targets[2] = fixture.targets[5];
        fixture.world.target_count = 3;
        IvnTarget origin[3]; memcpy(origin,fixture.targets,sizeof(origin));
        IvnResultClassificationPackage package = {&fixture.profile,origin,3,producer,
            {next[0],next[1]}};
        IvnStateCopy actual={0}, expected={0}, before={0}, start={0};
        ok(ivn_state_copy(&actual,&fixture.world,&fixture.journal));
        memcpy(actual.events,fixture.history,sizeof(fixture.history));
        IvnArmBridge bridge=fixture.bridge; bridge.world=&actual.world;
        full_clone(&before,&actual);IvnArmBridge old_bridge=bridge;
        ok(ivn_result_classification_admit(&actual,&bridge,&package));
        check(admission_matches(&actual,&bridge,&before,&old_bridge,&package));
        if(!cases) {
            actual.world.cpu[1].frames[IVN_MAX_FRAMES-1].sp^=4;
            check(!admission_matches(&actual,&bridge,&before,&old_bridge,&package));
            actual.world.cpu[1].frames[IVN_MAX_FRAMES-1].sp^=4;++witness_controls;
            actual.events[511].a^=1;
            check(!admission_matches(&actual,&bridge,&before,&old_bridge,&package));
            actual.events[511].a^=1;++witness_controls;
            bridge.cycles[1]^=1;
            check(!admission_matches(&actual,&bridge,&before,&old_bridge,&package));
            bridge.cycles[1]^=1;++witness_controls;
            actual.regions[0].bytes[0x500]^=1;
            check(!admission_matches(&actual,&bridge,&before,&old_bridge,&package));
            actual.regions[0].bytes[0x500]^=1;++witness_controls;
            check(admission_matches(&actual,&bridge,&before,&old_bridge,&package));
        }
        check(actual.world.target_count==6);
        check(!memcmp(producer,fixture.bridge.bank,sizeof(producer)));
        check(!memcmp(&producer_bridge,&fixture.bridge,sizeof(producer_bridge)));
        full_clone(&expected,&actual);full_clone(&start,&actual);
        ok(ivn_result_classification_expected(&actual,&expected,&package));
        check(expected.world.cpu[0].r[6]==classification_oracle[row][0]);
        check(expected.world.cpu[0].r[15]==fixture.profile.stop[classification_oracle[row][2]]);
        check(expected.world.cpu[0].cpsr==((start.world.cpu[0].cpsr&~(IVN_N|IVN_Z))|classification_oracle[row][1]));
        check(expected.world.cpu[0].flags_known==(start.world.cpu[0].flags_known|IVN_N|IVN_Z));
        check(ivn_result_classification_run(&actual,&bridge,&package)==IVN_DONE);
        check(!memcmp(&producer_bridge,&fixture.bridge,sizeof(producer_bridge)));
        preserved(&actual,&expected);
        check(bridge.cycles[0]==19 && bridge.cycles[1]==29 && bridge.compiled_instructions[0]==43 &&
            bridge.compiled_instructions[1]==47 && bridge.path_hash[0]==0xc20f4d84 && bridge.path_hash[1]==0x87654321);
        ok(ivn_state_guards(&actual));++cases;
        ivn_state_release(&start);ivn_state_release(&before);ivn_state_release(&expected);ivn_state_release(&actual);
    }
    for (unsigned fault=0;fault<15;++fault) {
        setup(1,15,0,0,4,0,3);
        IvnArmBank next[2];IvnArmSite witness[3];producer_fixture(next,witness);
        IvnArmBank producer[2]={fixture.bridge.bank[0],fixture.bridge.bank[1]};
        IvnResultClassificationPackage package={&fixture.profile,fixture.targets,6,producer,
            {next[0],next[1]}};
        IvnStateCopy actual={0},before={0};
        ok(ivn_state_copy(&actual,&fixture.world,&fixture.journal));memcpy(actual.events,fixture.history,sizeof(fixture.history));
        IvnArmBridge bridge=fixture.bridge;bridge.world=&actual.world;
        if(fault==0)actual.world.cpu[0].known&=~1u;
        if(fault==1)actual.world.cpu[1].deadline=102;
        if(fault==2)bridge.cycles[0]=UINT64_MAX-2u;
        if(fault==3)bridge.bank[0].sites=NULL;
        if(fault==4)package.origin_count=5;
        if(fault==5)fixture.sites[3].fn=fixture.profile.function[0];
        if(fault==6)package.producer_bank=bridge.bank;
        if(fault==7)witness[0].fn=fixture.profile.function[0];
        if(fault==8)witness[0].word^=1;
        if(fault==9)actual.world.cpu[0].known&=~2u;
        if(fault==10)actual.world.cpu[0].r[1]=actual.world.cpu[0].r[8]=0x1040;
        if(fault==11)actual.maps[2]=(IvnMap){1,0x8000,0x1000,0x800,7};
        if(fault==12)actual.world.cpu[0].banks[2].low=4,actual.world.cpu[0].banks[2].high=8;
        if(fault==13)bridge.bank[1].compiled_cpu=authored_cpu0_static;
        if(fault==14)actual.targets[0].pc^=4;
        full_clone(&before,&actual);IvnArmBridge old_bridge=bridge;
        check(ivn_result_classification_admit(&actual,&bridge,&package)!=IVN_OK);
        preserved(&actual,&before);check(!memcmp(&bridge,&old_bridge,sizeof(bridge)));
        ++controls;ivn_state_release(&before);ivn_state_release(&actual);
    }
    for(unsigned fault=0;fault<4;++fault) {
        setup(1,15,0,0,4,0,3);
        IvnArmBank next[2];IvnArmSite witness[3];producer_fixture(next,witness);
        IvnArmBank producer[2]={fixture.bridge.bank[0],fixture.bridge.bank[1]};
        IvnResultClassificationPackage package={&fixture.profile,fixture.targets,6,producer,{next[0],next[1]}};
        IvnStateCopy actual={0},before={0};
        ok(ivn_state_copy(&actual,&fixture.world,&fixture.journal));memcpy(actual.events,fixture.history,sizeof(fixture.history));
        full_clone(&before,&actual);IvnArmBridge bridge=fixture.bridge;bridge.world=&actual.world;
        if(fault==0)actual.journal.capacity=256; /* Exact reported 256/512/count3 case. */
        if(fault==1)actual.journal.capacity=0;
        if(fault==2)actual.journal_capacity=513;
        if(fault==3)actual.journal.capacity=actual.journal_capacity=SIZE_MAX/sizeof(IvnEvent)+1;
        IvnStateCopy raw_before=actual;IvnArmBridge old_bridge=bridge;
        check(ivn_result_classification_admit(&actual,&bridge,&package)==IVN_INVALID);
        check(ivn_result_classification_run(&actual,&bridge,&package)==IVN_INVALID);
        check(ivn_result_classification_expected(&actual,&before,&package)==IVN_INVALID);
        check(!memcmp(&actual,&raw_before,sizeof(actual)) && !memcmp(&bridge,&old_bridge,sizeof(bridge)));
        actual.journal.capacity=actual.journal_capacity=512;
        check(raw_equal(&actual,&before));preserved(&actual,&before);++controls;
        ivn_state_release(&before);ivn_state_release(&actual);
    }
    printf("AUTHORED_CLASSIFICATION_PACKAGE_PASS positives=%u rejects=%u witness_controls=%u assertions=%u original_execution=0\n",cases,controls,witness_controls,assertions);
    return 0;
}
