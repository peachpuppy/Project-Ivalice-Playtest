/* Invented native component and full scoped-factory controls only. */
#include "../runtime/ivalice_native_caller_decision.c"
#define event_equal fixture_event_equal
#define main prior_return_fixture_main_not_run
#include "return_epilogue_test.c"
#undef main
#undef event_equal
#include "caller_decision_reference.h"
#include "fixtures/caller-decision-v1/independent/packet01/vectors01.h"

extern const NdsDispatchEntry g_dispatch_caller_decision_cpu0[];
extern const unsigned g_dispatch_caller_decision_cpu0_len;
extern unsigned caller_decision_cpu0_static(void);
static unsigned cd_semantic,cd_taken,cd_skipped,cd_producer,cd_rejects,cd_callbacks;
static unsigned cd_mutation;
static void (*cd_function(uint32_t pc))(void)
{
    for(unsigned i=0;i<g_dispatch_caller_decision_cpu0_len;++i)
        if(g_dispatch_caller_decision_cpu0[i].addr==pc && !g_dispatch_caller_decision_cpu0[i].thumb)
            return g_dispatch_caller_decision_cpu0[i].fn;
    return NULL;
}
static void cd_copy(void){++new_callbacks;cd_function(0x1000)();}
static void cd_parent_return(void){++new_callbacks;cd_function(0x1004)();}
static void cd_compare(void)
{
    ++cd_callbacks;cd_function(0x1100)();
    if(cd_mutation==1)g_cp15_class_ready=1;
    if(cd_mutation==2)g_cpu.cpsr^=IVN_C;
}
static void cd_return(void){++cd_callbacks;cd_function(0x1104)();}
static void cd_unused(void){}
static StatusRouteProfile cd_lineage;
static IvnCallerDecisionProfile cd_profile;
static IvnCallerDecisionPackage cd_package;
static IvnArmSite cd_sites[4];static IvnArmEdge cd_edges[3];static IvnTarget cd_origin[96];
static uint32_t cd_branch(uint32_t from,uint32_t to)
{return 0xeb000000u|((uint32_t)(((int64_t)to-from-8)/4)&0xffffffu);}
static void cd_word(uint32_t address,uint32_t value){put(address,value);}
static void cd_stack(unsigned slot,uint32_t word,unsigned state)
{for(unsigned byte=0;byte<4;++byte){f.stack[slot*4+byte]=(uint8_t)(word>>(byte*8));f.stack_state[slot*4+byte]=(uint8_t)state;}}
static void cd_setup(unsigned pattern,unsigned q,unsigned remaining)
{
    setup((pattern*17u)&127u,q,remaining);cd_callbacks=cd_mutation=0;
    /* New invented nested allocation includes R3 and six callee registers,
     * matching the retained source family, unlike broad old component masks. */
    f.profile.restore_mask=0x83f8;f.profile.word[1]=0xe8bd83f8;f.profile.prologue_word=0xe92d43f8;
    f.profile.stop_word=0xe3500000;f.profile.function[0]=cd_copy;f.profile.function[1]=cd_parent_return;
    f.sites[0].fn=cd_copy;f.sites[1].fn=cd_parent_return;f.sites[1].word=0xe8bd83f8;
    f.sites[1].writes=0x23f8;f.sites[1].register_list=0x83f8;f.sites[2].word=0xe3500000;
    cd_word(0x1004,0xe8bd83f8);cd_word(0xf00,0xe92d43f8);cd_word(0x1100,0xe3500000);
    memset(&cd_lineage,0,sizeof(cd_lineage));cd_lineage.version=1;cd_lineage.variant=25;
    const uint32_t pc[25]={0x12f0,0x12f4,0x12f8,0x12fc,0x1340,0x1344,0x1348,
        0x10e8,0x10ec,0x10f0,0x10f4,0x10f8,0x10fc,0xf00,0xf04,0xf08,0xf0c,0xf10,0xf14,0xf18,
        0x1500,0x1504,0x1508,0x150c,0x1510};
    memcpy(cd_lineage.pc,pc,sizeof(pc));
    for(unsigned i=0;i<25;++i)cd_lineage.function[i]=cd_unused;
    cd_lineage.compiled_cpu[0]=cpu0;cd_lineage.compiled_cpu[1]=cpu1;
    cd_lineage.outer_save=0x41f0;cd_lineage.nested_save=0x43f8;
    for(unsigned i=0;i<4;++i){cd_lineage.body_source[i]=cd_lineage.nested_source[i]=i;
        cd_lineage.body_destination[i]=4+i;cd_lineage.nested_destination[i]=i==3?9:4+i;}
    cd_lineage.literal_pc[0]=0x1308;cd_lineage.literal_pc[1]=0x134c;
    cd_lineage.literal_value[0]=0x4000;cd_lineage.literal_value[1]=0x10e8;
    cd_lineage.stop[0]=0x1300;cd_lineage.stop[1]=0x1100;cd_lineage.stop[2]=cd_lineage.stop[3]=0xf1c;
    cd_lineage.stop_word[0]=0xe1a01001;cd_lineage.stop_word[1]=0xe3500000;
    cd_lineage.stop_word[2]=cd_lineage.stop_word[3]=0xe1a05000;cd_lineage.peer_pc=0x6000;
    ok(status_route_profile_validate(&cd_lineage));
    /* Add source-bound outer provenance to the existing authored219 origin,
     * before running any producer. Never modify a verified parent result. */
    const uint32_t extra[7]={0x12fc,0x1340,0x1344,0x1348,0x10e8,0x1300,0x134c};
    const uint32_t words[7]={cd_branch(0x12fc,0x1340),0xe59fc004,0xe3a03000,0xe12fff1c,
        0xe92d41f0,0xe1a01001,0x10e8};
    size_t old_count=f.w.target_count;
    for(unsigned i=0;i<7;++i){cd_word(extra[i],words[i]);
        if(i!=6){f.targets[f.w.target_count++]=(IvnTarget){0,extra[i],0,31};mark(extra[i]);}}
    f.classification_package.origin_count=f.post_package.origin_count=f.w.target_count;
    memcpy(f.origin,f.targets,f.w.target_count*sizeof(IvnTarget));size_t count=f.w.target_count;
    for(unsigned i=0;i<23;++i){uint32_t address=i<21?f.post.pc[i]:f.post.stop[i-21];unsigned found=0;
        for(size_t k=0;k<count;++k)found+=(unsigned)(!f.origin[k].cpu && f.origin[k].pc==address);
        if(!found)f.origin[count++]=(IvnTarget){0,address,0,31};}
    f.package.origin_count=count;
    check(old_count==9 && f.w.target_count==15);
    f.w.cpu[0].frames[0]=(IvnFrame){0,0x1300,31,0x3038};
    const uint32_t outer[6]={0x13579bdf,0x2468ace0,0x76543210,0xfedcba98,0x81020304,0x1300};
    for(unsigned i=0;i<6;++i)cd_stack(8+i,outer[i],i<5 && (pattern&(1u<<i))?IVN_OPAQUE:IVN_KNOWN);
    cd_word(0x1104,0xd8bd81f0);cd_word(0x1108,0xe1a02002);
    memcpy(cd_origin,f.origin,count*sizeof(IvnTarget));
    const uint32_t added[3]={0x1000,0x1004,0x1100};
    for(unsigned i=0;i<3;++i){unsigned found=0;
        for(size_t k=0;k<count;++k)found+=(unsigned)(!cd_origin[k].cpu && cd_origin[k].pc==added[i]);
        if(!found)cd_origin[count++]=(IvnTarget){0,added[i],0,31};}
    cd_profile=(IvnCallerDecisionProfile){1,{0x1100,0x1104},{0xe3500000,0xd8bd81f0},
        {0x1108,0x1300},{0xe1a02002,0xe1a01001},0x81f0,{cd_compare,cd_return},{caller_decision_cpu0_static,cpu1}};
    cd_sites[0]=(IvnArmSite){0x1100,0xe3500000,1,0,0,IVNA_DATA,0,cd_compare,0};
    cd_sites[1]=(IvnArmSite){0x1104,0xd8bd81f0,0x2000,0x21f0,IVN_N|IVN_Z|IVN_V,IVNA_RETURN,0x81f0,cd_return,0};
    cd_sites[2]=(IvnArmSite){0x1108,0xe1a02002,0,0,0,IVNA_DATA,0,NULL,0};
    cd_sites[3]=(IvnArmSite){0x1300,0xe1a01001,0,0,0,IVNA_DATA,0,NULL,0};
    cd_edges[0]=(IvnArmEdge){0x1100,0x1104};cd_edges[1]=(IvnArmEdge){0x1104,0x1108};cd_edges[2]=(IvnArmEdge){0x1104,0x1300};
    cd_package=(IvnCallerDecisionPackage){&cd_profile,&f.package,&cd_lineage,cd_origin,count,
        {{0,caller_decision_cpu0_static,cd_sites,4,cd_edges,3},{1,cpu1,NULL,0,NULL,0}}};
    ok(ivn_validate(&f.w));ok(ivn_caller_decision_profile(&cd_package));
}

static unsigned semantic_cursor;
static IvnResult cd_semantic_step(IvnWorld *w,unsigned cpu,void *arg)
{
    Component *component=arg;
    if(cpu || semantic_cursor>=2 || w!=component->bridge->world || w->cpu[0].r[15]!=0x5000u+4u*semantic_cursor)return IVN_INVALID;
    IvnResult z=ivn_arm_step(component->bridge,0);
    if(z==IVN_OK)z=ivn_journal_drain(component->journal,w);
    if(z==IVN_OK)++semantic_cursor;
    return z;
}
static void cd_semantics(void)
{
    const unsigned saved[5]={2,4,6,8,10};
    for(unsigned row=0;row<CO_VECTOR_COUNT;++row){const CoVector *v=co_vectors+row;const CoSeed *s=co_seeds+v->seed;
        setup(0,v->quantum,v->remaining);IvaliceNativeCpuContext *c=f.w.cpu;
        memcpy(c->r,s->r,sizeof(c->r));c->r[0]=v->value;c->known=v->known_before;c->cpsr=v->cpsr_before;c->flags_known=v->flags_known_before;
        c->depth=s->depth;c->banks[0].low=0x7000;c->banks[0].high=0x7100;c->banks[0].sp=0x7020;
        for(unsigned i=0;i<8;++i)c->frames[i]=(IvnFrame){0,0x5400,31,0x7018};
        c->steps=s->steps;c->step_limit=UINT64_MAX;c->memory_ops=s->memory_ops;c->memory_limit=UINT64_MAX;
        f.w.now=s->now;f.w.time_limit=UINT64_MAX;f.w.turns=s->turns;f.w.turn_limit=UINT64_MAX;f.w.cpu[1].deadline=UINT64_MAX;
        f.maps[0].guest=0x5000;f.maps[1].guest=0x7000;
        const uint32_t pcs[4]={0x5000,0x5004,0x5008,0x5400},words[4]={0xe3500000,0xd8bd8554,0xe1a01001,0xe1a02002};
        for(unsigned i=0;i<4;++i)for(unsigned k=0;k<4;++k){unsigned off=pcs[i]-0x5000+k;
            f.code[off]=(uint8_t)(words[i]>>(8*k));f.code_permissions[off]=IVN_R|IVN_X;}
        for(unsigned i=0;i<6;++i)cd_stack(i,s->saved_words[i],i<5 && (v->pattern&(1u<<i))?IVN_OPAQUE:IVN_KNOWN);
        f.journal.count=s->history_count;for(unsigned i=0;i<512;++i)f.history[i].time=s->now-1;
        for(unsigned i=0;i<4;++i)f.component_targets[i]=(IvnTarget){0,pcs[i],0,31};
        f.component_targets[4]=(IvnTarget){1,0x6000,1,31};f.component_targets[5]=(IvnTarget){1,0x6002,1,31};f.w.targets=f.component_targets;f.w.target_count=6;
        IvnArmSite sites[4]={{0x5000,0xe3500000,1,0,0,IVNA_DATA,0,NULL,0},
            {0x5004,0xd8bd8554,0x2000,0x2554,IVN_N|IVN_Z|IVN_V,IVNA_RETURN,0x8554,NULL,0},
            {0x5008,words[2],0,0,0,IVNA_DATA,0,NULL,0},{0x5400,words[3],0,0,0,IVNA_DATA,0,NULL,0}};
        sites[0].fn=cd_function(0x5000);sites[1].fn=cd_function(0x5004);check(sites[0].fn && sites[1].fn);
        IvnArmEdge edges[3]={{0x5000,0x5004},{0x5004,0x5008},{0x5004,0x5400}};
        f.bridge.bank[0]=(IvnArmBank){0,caller_decision_cpu0_static,sites,4,edges,3};
        f.bridge.cycles[0]=s->cycles;f.bridge.compiled_instructions[0]=s->compiled;f.bridge.path_hash[0]=s->path;
        ok(ivn_validate(&f.w));
        CallerReference before={0},local;memcpy(before.r,c->r,sizeof(before.r));before.known=c->known;before.cpsr=c->cpsr;before.flags_known=c->flags_known;
        before.depth=c->depth;before.quantum=v->quantum;before.remaining=v->remaining;before.path=s->path;
        before.steps=s->steps;before.memory=s->memory_ops;before.cycles=s->cycles;before.compiled=s->compiled;before.now=s->now;before.turns=s->turns;before.history=s->history_count;
        CallerReferenceEffects effects=caller_reference(&local,&before,saved,s->saved_words,v->pattern,0x5000,0x5004,0x5008,0x5400);
        check(effects.taken==v->take && effects.reads==v->reads && effects.events==v->events && effects.cycles==(v->take?8u:2u));
        check(local.known==v->known_after && local.cpsr==v->cpsr_after && local.flags_known==v->flags_known_after && local.r[0]==v->r0_after);
        for(unsigned i=0;i<5;++i)check(local.r[saved[i]]==v->restored_after[i]);
        check(local.r[13]==v->sp_after && local.r[15]==v->pc_after && local.depth==v->depth_after && local.remaining==v->remaining_after && local.path==v->path_after);
        check(local.steps==v->steps_after && local.memory==v->memory_after && local.cycles==v->cycles_after && local.compiled==v->compiled_after && local.now==v->now_after && local.turns==v->turns_after && local.history==v->history_after);
        IvnWorld expected;memcpy(&expected,&f.w,sizeof(expected));IvaliceNativeCpuContext *want=expected.cpu;
        memcpy(want->r,local.r,sizeof(want->r));want->known=local.known;want->cpsr=local.cpsr;want->flags_known=local.flags_known;want->depth=local.depth;
        want->steps=local.steps;want->memory_ops=local.memory;expected.now=local.now;expected.turns=local.turns;expected.next_cpu=0;expected.remaining=local.remaining;
        IvnArmBridge expected_bridge;memcpy(&expected_bridge,&f.bridge,sizeof(expected_bridge));
        expected_bridge.active=0;expected_bridge.hooks=1;expected_bridge.memory_index=v->reads;expected_bridge.opaque_restored=v->opaque_after;
        expected_bridge.call_hooks=0;expected_bridge.site=sites+1;expected_bridge.cycles[0]=local.cycles;expected_bridge.compiled_instructions[0]=local.compiled;expected_bridge.path_hash[0]=local.path;
        IvnEvent history[512];memcpy(history,f.history,sizeof(history));
        IvnStateCopy memory={0};ok(ivn_state_copy(&memory,&f.w,&f.journal));
        Component component={&f.bridge,&f.journal};const IvnNativeStep steps[2]={cd_semantic_step,cd_semantic_step};semantic_cursor=0;
        check(ivn_run_counted_to_stop(&f.w,steps,&component,0,v->pc_after)==IVN_DONE);check(semantic_cursor==2);
        if(v->events){IvnEvent event={IVN_RETURNED,0,0x5004,0x5400,v->event_depth,v->event_time};
            check(fixture_event_equal(f.history+s->history_count,&event));check(fixture_event_equal(f.w.events,&event));
            memcpy(history+s->history_count,f.history+s->history_count,sizeof(IvnEvent));memcpy(expected.events,f.w.events,sizeof(IvnEvent));}
        check(f.journal.count==v->history_after && !memcmp(history,f.history,sizeof(history)));
        check(!memcmp(&f.w,&expected,sizeof(expected)) && !memcmp(&f.bridge,&expected_bridge,sizeof(expected_bridge)));
        for(size_t i=0;i<f.w.region_count;++i){IvnRegion *actual=f.regions+i,*old=memory.regions+i;
            check(!memcmp(actual->bytes,old->bytes,actual->size));check(!memcmp(actual->state,old->state,actual->size));check(!memcmp(actual->permissions,old->permissions,actual->size));}
        ok(ivn_state_guards(&memory));ivn_state_release(&memory);
        ++cd_semantic;if(v->take)++cd_taken;else ++cd_skipped;
    }
}
static IvnResult cd_start(IvnStateCopy *a,IvnArmBridge *b,IvnCallerDecisionInput **h)
{
    ok(ivn_state_copy(a,&f.w,&f.journal));memcpy(a->events,f.history,sizeof(f.history));
    *b=f.bridge;b->world=&a->world;
    return ivn_caller_decision_produce_input(a,b,&cd_package,h);
}
static void cd_producers(void)
{
    static const unsigned schedules[10][2]={{1,0},{1,1},{2,0},{2,1},{2,2},{4,0},{4,1},{4,2},{4,3},{4,4}};
    const unsigned saved[5]={4,5,6,7,8};
    const uint32_t outer[6]={0x13579bdf,0x2468ace0,0x76543210,0xfedcba98,0x81020304,0x1300};
    for(unsigned pattern=0;pattern<32;++pattern)for(unsigned schedule=0;schedule<10;++schedule){
        cd_setup(pattern,schedules[schedule][0],schedules[schedule][1]);
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;IvnCallerDecisionWitness before,after;
        IvnResult z=cd_start(&a,&b,&h);
        if(z!=IVN_OK)fprintf(stderr,"CALLER_FACTORY result=%s pattern=%u schedule=%u parent_callbacks=%u\n",ivn_result_name(z),pattern,schedule,new_callbacks);
        ok(z);check(h && new_callbacks==2 && cd_callbacks==0);
        check(!ivn_caller_decision_actual(h) && !ivn_caller_decision_bridge(h));
        ok(ivn_caller_decision_observe(h,&cd_package,&before));
        /* The verified parent is used as-is: no R0/flags/world rewrite to make
         * broad semantic vectors look like reachable factory cases. */
        check(before.scalar.r[0]==0 && before.taken==1 && before.scalar.cpsr==0x6000005f);
        CallerReference input={0},expected;memcpy(input.r,before.scalar.r,sizeof(input.r));
        input.known=before.scalar.known;input.cpsr=before.scalar.cpsr;input.flags_known=before.scalar.flags_known;
        input.depth=before.depth;input.quantum=before.scalar.quantum[0];input.remaining=before.scalar.remaining;input.path=before.scalar.path[0];
        input.steps=before.scalar.steps[0];input.memory=before.scalar.memory[0];input.cycles=before.scalar.cycles[0];input.compiled=before.scalar.compiled[0];
        input.now=before.scalar.now;input.turns=before.scalar.turns;input.history=before.scalar.journal_count;
        CallerReferenceEffects effect=caller_reference(&expected,&input,saved,outer,pattern,0x1100,0x1104,0x1108,0x1300);
        check(effect.taken && effect.reads==6 && effect.events==1);
        IvaliceNativeCpuContext parent;memcpy(&parent,h->input.world.cpu,sizeof(parent));
        check(ivn_caller_decision_run(h,&cd_package,&after)==IVN_DONE);check(cd_callbacks==2);
        const IvnStateCopy *actual=ivn_caller_decision_actual(h);const IvnArmBridge *bridge=ivn_caller_decision_bridge(h);
        check(actual && bridge && bridge->world==&actual->world);
        check(!memcmp(after.scalar.r,expected.r,sizeof(expected.r)) && after.scalar.known==expected.known);
        check(after.scalar.cpsr==expected.cpsr && after.scalar.flags_known==expected.flags_known && after.depth==expected.depth);
        check(after.scalar.steps[0]==expected.steps && after.scalar.memory[0]==expected.memory && after.scalar.cycles[0]==expected.cycles && after.scalar.compiled[0]==expected.compiled);
        check(after.scalar.now==expected.now && after.scalar.turns==expected.turns && after.scalar.remaining==expected.remaining && after.scalar.path[0]==expected.path && after.scalar.journal_count==expected.history);
        check(!memcmp(actual->world.cpu[0].frames,parent.frames,sizeof(parent.frames)));
        ok(ivn_caller_decision_observe(h,&cd_package,&after));
        check(ivn_caller_decision_run(h,&cd_package,&after)==IVN_INVALID && cd_callbacks==2);
        ivn_caller_decision_input_release(h);ivn_state_release(&a);++cd_producer;
    }
}
static void cd_denials(void)
{
    /* Resource shortages are installed at the invented219 boundary. The
     * parent runs normally; no successful parent or child world is repaired. */
    for(unsigned control=0;control<8;++control){cd_setup(0,4,0);
        switch(control){
        case 0:f.w.cpu[0].step_limit=f.w.cpu[0].steps+18;break;
        case 1:f.w.time_limit=f.w.now+18;break;
        case 2:f.w.turn_limit=f.w.turns+18;break;
        case 3:f.w.cpu[0].memory_limit=f.w.cpu[0].memory_ops+14;break;
        case 4:f.journal.count=509;break;
        case 5:f.w.cpu[1].deadline=f.w.now+19;break;
        case 6:f.bridge.cycles[0]=UINT64_MAX-33;break;
        default:f.bridge.compiled_instructions[0]=UINT64_MAX-18;break;
        }
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;
        IvnResult z=cd_start(&a,&b,&h);check(z!=IVN_OK && !h && !cd_callbacks && new_callbacks==2);
        ivn_state_release(&a);++cd_rejects;
    }
    for(unsigned control=0;control<11;++control){cd_setup(0,4,0);
        switch(control){
        case 0:cd_profile.word[0]^=1;break;
        case 1:cd_profile.word[1]^=0x10000000u;break;
        case 2:cd_profile.restore_mask|=1;break;
        case 3:cd_sites[1].flags_required=0;break;
        case 4:cd_sites[2].fn=cd_compare;break;
        case 5:cd_profile.compiled_cpu[0]=cpu1;break;
        case 6:cd_lineage.outer_save^=0x10;break;
        case 7:cd_origin[cd_package.origin_count-1]=cd_origin[0];break;
        case 8:f.w.cpu[0].known&=~1u;break;
        case 9:cd_lineage.compiled_cpu[0]=cpu1;break;
        default:g_cp15_class_ready=1;break;
        }
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;
        IvnResult z=cd_start(&a,&b,&h);check(z!=IVN_OK && !h && !cd_callbacks);
        if(control==10)check(g_cp15_class_ready==1);
        ivn_state_release(&a);++cd_rejects;
    }
    /* Selected stack/source/provenance negatives: still no new callbacks. */
    for(unsigned control=0;control<8;++control){cd_setup(0,4,0);
        switch(control){
        case 0:cd_stack(13,0x1304,IVN_KNOWN);break;
        case 1:cd_stack(13,0x1300,IVN_OPAQUE);break;
        case 2:f.stack_state[32]=IVN_SCRATCH;break;
        case 3:f.stack_state[33]=IVN_UNKNOWN;break;
        case 4:f.stack_permissions[32]=IVN_R;break;
        case 5:f.w.cpu[0].frames[0].sp+=4;break;
        case 6:cd_word(0x134c,0x10ec);break;
        default:cd_word(0x1108,0xe1a03003);break;
        }
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;
        check(cd_start(&a,&b,&h)!=IVN_OK && !h && !cd_callbacks);
        ivn_state_release(&a);++cd_rejects;
    }
    for(unsigned control=0;control<5;++control){cd_setup(0,4,0);
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;ok(cd_start(&a,&b,&h));
        const IvnStateCopy *parent=ivn_return_epilogue_actual(h->predecessor);
        IvnCallerDecisionWitness *out;
        switch(control){
        case 0:out=(IvnCallerDecisionWitness *)h;break;
        case 1:out=(IvnCallerDecisionWitness *)h->input.events;break;
        case 2:out=(IvnCallerDecisionWitness *)h->reference.regions[0].bytes;break;
        case 3:out=(IvnCallerDecisionWitness *)&cd_lineage;break;
        default:out=(IvnCallerDecisionWitness *)&parent->world;break;
        }
        check(ivn_caller_decision_run(h,&cd_package,out)!=IVN_DONE && !cd_callbacks);
        IvnCallerDecisionWitness after;ok(ivn_caller_decision_observe(h,&cd_package,&after));
        ivn_caller_decision_input_release(h);ivn_state_release(&a);++cd_rejects;
    }
    for(unsigned control=1;control<=2;++control){cd_setup(0,4,0);
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;IvnCallerDecisionWitness out;
        ok(cd_start(&a,&b,&h));cd_mutation=control;
        check(ivn_caller_decision_run(h,&cd_package,&out)!=IVN_DONE && cd_callbacks==1);
        check(h->actual.world.cpu[0].memory_ops==h->input.world.cpu[0].memory_ops);
        check(!ivn_caller_decision_actual(h) && !ivn_caller_decision_bridge(h));
        check(ivn_caller_decision_run(h,&cd_package,&out)==IVN_INVALID && cd_callbacks==1);
        if(control==1)check(g_cp15_class_ready==1);
        ivn_caller_decision_input_release(h);ivn_state_release(&a);++cd_rejects;
    }
}
static void cd_padding_and_preservation(void)
{
    size_t padding=offsetof(IvnEvent,time)-offsetof(IvnEvent,b)-sizeof(uint32_t);
    check(padding>0);
    for(unsigned control=0;control<4;++control){cd_setup(0,4,0);
        IvnStateCopy a={0};IvnArmBridge b;IvnCallerDecisionInput *h=NULL;IvnCallerDecisionWitness out;
        ok(cd_start(&a,&b,&h));check(ivn_caller_decision_run(h,&cd_package,&out)==IVN_DONE);
        size_t index=h->input.journal.count;
        if(control==0){memset((uint8_t *)(h->actual.events+index)+offsetof(IvnEvent,b)+4,0x17,padding);
            memset((uint8_t *)h->actual.world.events+offsetof(IvnEvent,b)+4,0x29,padding);
            ok(ivn_caller_decision_observe(h,&cd_package,&out));}
        else{if(control==1)h->actual.events[index].b^=1;
            if(control==2)((uint8_t *)h->actual.events)[offsetof(IvnEvent,b)+4]^=1;
            if(control==3)h->actual.world.cpu[0].frames[0].sp=0;
            check(ivn_caller_decision_observe(h,&cd_package,&out)!=IVN_OK);++cd_rejects;}
        ivn_caller_decision_input_release(h);ivn_state_release(&a);
    }
}
#ifndef CALLER_DECISION_TEST_MAIN
#define CALLER_DECISION_TEST_MAIN main
#endif
int CALLER_DECISION_TEST_MAIN(int argc,char **argv)
{
    if(argc>2 || (argc==2 && strcmp(argv[1],"--semantics") && strcmp(argv[1],"--producer")))return 64;
    if(argc==1 || !strcmp(argv[1],"--semantics"))cd_semantics();
    if(argc==1 || !strcmp(argv[1],"--producer")){cd_producers();cd_denials();cd_padding_and_preservation();}
    printf("CALLER_DECISION_PASS semantic=%u taken=%u skipped=%u producer=%u rejects=%u checks=%u\n",
        cd_semantic,cd_taken,cd_skipped,cd_producer,cd_rejects,checks);
    return 0;
}
