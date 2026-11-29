/* Invented PUBLIC native fixtures only; no original input or image invocation. */
#include "ivalice_native_return_epilogue.h"
#include "ivalice_native_return_epilogue_abi.h"
#include "ivalice_native_checked_bus.h"
#include "ivalice_native_schedule.h"
#include "runtime_arm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include "return_epilogue_fixture.inc"
#include "fixtures/return-epilogue-v1/independent/packet01/vectors01.h"
extern unsigned authored_cpu0_static(void),authored_cpu1_static(void);
extern const NdsDispatchEntry g_dispatch_authored_cpu0[];
extern const unsigned g_dispatch_authored_cpu0_len;
extern const NdsDispatchEntry g_dispatch_return_lower_cpu0[];
extern const unsigned g_dispatch_return_lower_cpu0_len;
static unsigned checks,semantic_cases,producer_cases,rejects,new_callbacks,identity_calls;
static unsigned lower_mode,padding_cases;
static unsigned break_timing_after_copy;
static void check_at(int yes,unsigned line)
{++checks;if(!yes){fprintf(stderr,"RETURN_EPILOGUE_MISMATCH line=%u semantic=%u producer=%u rejects=%u\n",line,semantic_cases,producer_cases,rejects);exit(2);}}
#define check(x) check_at((x),__LINE__)
#define ok(x) check((x)==IVN_OK)
static void fatal(const char *why){fprintf(stderr,"AUTHORED_RETURN_REJECT %s\n",why);exit(86);}
static unsigned cpu0(void){++identity_calls;return authored_cpu0_static();}
static unsigned cpu1(void){++identity_calls;return authored_cpu1_static();}
static void (*function(uint32_t pc))(void)
{for(unsigned i=0;i<g_dispatch_authored_cpu0_len;++i)if(g_dispatch_authored_cpu0[i].addr==pc && !g_dispatch_authored_cpu0[i].thumb)return g_dispatch_authored_cpu0[i].fn;return NULL;}
static void (*new_function(uint32_t pc))(void)
{if(!lower_mode)return function(pc);for(unsigned i=0;i<g_dispatch_return_lower_cpu0_len;++i)
    if(g_dispatch_return_lower_cpu0[i].addr==pc && !g_dispatch_return_lower_cpu0[i].thumb)return g_dispatch_return_lower_cpu0[i].fn;return NULL;}
static void copy_callback(void){++new_callbacks;new_function(0x1000)();if(break_timing_after_copy)g_cp15_class_ready=1;}
static void return_callback(void){++new_callbacks;new_function(0x1004)();}
typedef struct Fixture {
    IvnWorld w;IvnEventJournal journal;IvnArmBridge bridge;
    IvnRegion regions[4];IvnMap maps[8];IvnTarget targets[64],origin[64],component_targets[8];
    IvnResultClassificationProfile classification;IvnResultClassificationPackage classification_package;
    IvnPostClassificationProfile post;IvnPostClassificationPackage post_package;
    IvnReturnEpilogueProfile profile;IvnReturnEpiloguePackage package;
    IvnArmSite class_sites[4],older_sites[4],post_sites[23],sites[3];
    IvnArmEdge class_edges[3],older_edges[3],post_edges[23],edges[2];IvnArmBank older_bank[2];
    IvnEvent history[512];
    uint8_t code[0x1100],code_state[0x1100],code_permissions[0x1100];
    uint8_t stack[256],stack_state[256],stack_permissions[256];
    uint8_t data[16],data_state[16],data_permissions[16];
    uint8_t peer[0x1100],peer_state[0x1100],peer_permissions[0x1100];
} Fixture;
static Fixture f;
static void put(uint32_t pc,uint32_t word)
{check(pc>=0xf00 && pc<=0x1ffc);for(unsigned k=0;k<4;++k)f.code[pc-0xf00+k]=(uint8_t)(word>>(8*k));}
static void mark(uint32_t pc)
{memset(f.code_permissions+pc-0xf00,IVN_R|IVN_X,4);}
static void stack_words(unsigned pattern,const uint32_t words[8])
{for(unsigned i=0;i<8;++i)for(unsigned k=0;k<4;++k){f.stack[4*i+k]=(uint8_t)(words[i]>>(8*k));f.stack_state[4*i+k]=(uint8_t)(i<7 && (pattern&(1u<<i))?IVN_OPAQUE:IVN_KNOWN);}}
static void setup(unsigned pattern,unsigned quantum,unsigned remaining)
{
    memset(&f,0,sizeof(f));memset(f.code,0xa5,sizeof(f.code));memset(f.stack,0x5a,sizeof(f.stack));
    memset(f.data,0x71,sizeof(f.data));memset(f.peer,0x93,sizeof(f.peer));
    memset(f.code_state,IVN_KNOWN,sizeof(f.code_state));memset(f.stack_state,IVN_KNOWN,sizeof(f.stack_state));
    memset(f.data_state,IVN_KNOWN,sizeof(f.data_state));memset(f.peer_state,IVN_KNOWN,sizeof(f.peer_state));
    memset(f.code_permissions,IVN_R|IVN_W,sizeof(f.code_permissions));memset(f.stack_permissions,IVN_R|IVN_W,sizeof(f.stack_permissions));
    memset(f.data_permissions,IVN_R|IVN_W,sizeof(f.data_permissions));memset(f.peer_permissions,IVN_R|IVN_W,sizeof(f.peer_permissions));
    for(unsigned i=0;i<26;++i)put(re_all_words[i][0],re_all_words[i][1]);
    put(RE_CALL_PC,RE_CALL_WORD);put(RE_PROLOGUE_PC,0xe92d4fb0);put(RE_STOP_PC,0xe3520000);
    f.peer[0]=3;f.peer[1]=0xdf;f.peer[2]=0x70;f.peer[3]=0x47;memset(f.peer_permissions,IVN_R|IVN_X,4);
    f.regions[0]=(IvnRegion){0xf00,sizeof(f.code),f.code,f.code_state,f.code_permissions};
    f.regions[1]=(IvnRegion){0x3000,sizeof(f.stack),f.stack,f.stack_state,f.stack_permissions};
    f.regions[2]=(IvnRegion){0x4000,sizeof(f.data),f.data,f.data_state,f.data_permissions};
    f.regions[3]=(IvnRegion){0x5000,sizeof(f.peer),f.peer,f.peer_state,f.peer_permissions};
    f.maps[0]=(IvnMap){0,0xf00,0xf00,sizeof(f.code),7};f.maps[1]=(IvnMap){0,0x3000,0x3000,256,3};
    f.maps[2]=(IvnMap){0,0x4000,0x4000,16,3};f.maps[3]=(IvnMap){1,0x6000,0x5000,4,5};
    f.maps[4]=(IvnMap){1,0x7800,0x5100,0x1000,3};f.w.regions=f.regions;f.w.region_count=4;f.w.maps=f.maps;f.w.map_count=5;
    f.classification=(IvnResultClassificationProfile){1,0xfd0,9,{0xfd8,0xfe8},{0xe3540000,0xe3550000},
        {NULL,NULL},{cpu0,cpu1}};
    f.classification.function[0]=function(0xfd0);f.classification.function[1]=function(0xfd4);
    f.class_sites[0]=(IvnArmSite){0xfd0,0xe1b09000,1,512,0,IVNA_DATA,0,f.classification.function[0],0};
    f.class_sites[1]=(IvnArmSite){0xfd4,0x1a000003,0,0,IVN_Z,IVNA_BRANCH,0,f.classification.function[1],0};
    f.class_sites[2]=(IvnArmSite){0xfd8,0xe3540000,0,0,0,IVNA_DATA,0,NULL,0};
    f.class_sites[3]=(IvnArmSite){0xfe8,0xe3550000,0,0,0,IVNA_DATA,0,NULL,0};
    f.class_edges[0]=(IvnArmEdge){0xfd0,0xfd4};f.class_edges[1]=(IvnArmEdge){0xfd4,0xfd8};f.class_edges[2]=(IvnArmEdge){0xfd4,0xfe8};
    memcpy(f.older_sites,f.class_sites,sizeof(f.older_sites));memcpy(f.older_edges,f.class_edges,sizeof(f.older_edges));
    f.older_sites[0].fn=NULL;f.older_sites[0].reads=f.older_sites[0].writes=0;
    f.older_bank[0]=(IvnArmBank){0,cpu0,f.older_sites,4,f.older_edges,3};f.older_bank[1]=(IvnArmBank){1,cpu1,NULL,0,NULL,0};
    for(unsigned i=0;i<4;++i){f.targets[i]=(IvnTarget){0,f.class_sites[i].pc,0,31};mark(f.class_sites[i].pc);}
    f.targets[4]=(IvnTarget){1,0x6000,1,31};f.targets[5]=(IvnTarget){1,0x6002,1,31};
    f.targets[6]=(IvnTarget){0,RE_CALL_PC,0,31};f.targets[7]=(IvnTarget){0,RE_PROLOGUE_PC,0,31};f.targets[8]=(IvnTarget){0,RE_STOP_PC,0,31};
    mark(RE_CALL_PC);mark(RE_PROLOGUE_PC);mark(RE_STOP_PC);f.w.targets=f.targets;f.w.target_count=9;
    f.bridge.world=&f.w;f.bridge.reject=fatal;
    f.bridge.bank[0]=(IvnArmBank){0,cpu0,f.class_sites,4,f.class_edges,3};f.bridge.bank[1]=(IvnArmBank){1,cpu1,NULL,0,NULL,0};
    f.classification_package=(IvnResultClassificationPackage){&f.classification,f.targets,9,f.older_bank,{f.bridge.bank[0],f.bridge.bank[1]}};
    f.post.version=1;f.post.test[0]=4;f.post.test[1]=5;f.post.restore=6;f.post.store_base=7;f.post.store_value=8;f.post.status=2;f.post.temp=3;
    f.post.compiled_cpu[0]=cpu0;f.post.compiled_cpu[1]=cpu1;
    for(unsigned i=0;i<21;++i){f.post.pc[i]=re_post_roles[i][0];f.post.word[i]=re_post_roles[i][1];f.post.function[i]=function(f.post.pc[i]);
        f.post_sites[i]=re_post_sites[i];f.post_sites[i].fn=f.post.function[i];check(f.post.function[i]!=NULL);}
    f.post.stop[0]=0xfe0;f.post.stop[1]=0x1000;f.post.stop_word[0]=0xe12fff34;f.post.stop_word[1]=0xe1a00009;
    f.post_sites[21]=(IvnArmSite){0xfe0,0xe12fff34,0,0,0,IVNA_DATA,0,NULL,0};
    f.post_sites[22]=(IvnArmSite){0x1000,0xe1a00009,0,0,0,IVNA_DATA,0,NULL,0};memcpy(f.post_edges,re_post_edges,sizeof(f.post_edges));
    f.post_package=(IvnPostClassificationPackage){&f.post,&f.classification_package,f.targets,9,
        {{0,cpu0,f.post_sites,23,f.post_edges,23},{1,cpu1,NULL,0,NULL,0}}};
    memcpy(f.origin,f.targets,9*sizeof(IvnTarget));size_t count=9;
    for(unsigned i=0;i<23;++i){uint32_t pc=i<21?f.post.pc[i]:f.post.stop[i-21];unsigned found=0;
        for(size_t k=0;k<count;++k)found+=(unsigned)(!f.origin[k].cpu && f.origin[k].pc==pc);
        if(!found)f.origin[count++]=(IvnTarget){0,pc,0,31};}
    f.profile=(IvnReturnEpilogueProfile){1,{0x1000,0x1004},{0xe1a00009,0xe8bd8fb0},0x1100,0xe3520000,9,0x8fb0,
        RE_CALL_PC,RE_CALL_WORD,RE_PROLOGUE_PC,0xe92d4fb0,{copy_callback,return_callback},{cpu0,cpu1}};
    f.sites[0]=(IvnArmSite){0x1000,0xe1a00009,512,1,0,IVNA_DATA,0,copy_callback,0};
    f.sites[1]=(IvnArmSite){0x1004,0xe8bd8fb0,0x2000,0x2fb0,0,IVNA_RETURN,0x8fb0,return_callback,0};
    f.sites[2]=(IvnArmSite){0x1100,0xe3520000,0,0,0,IVNA_DATA,0,NULL,0};f.edges[0]=(IvnArmEdge){0x1000,0x1004};f.edges[1]=(IvnArmEdge){0x1004,0x1100};
    f.package=(IvnReturnEpiloguePackage){&f.profile,&f.post_package,f.origin,count,
        {{0,cpu0,f.sites,3,f.edges,2},{1,cpu1,NULL,0,NULL,0}}};
    for(unsigned cpu=0;cpu<2;++cpu){IvaliceNativeCpuContext *c=f.w.cpu+cpu;memset(c,0xa7,sizeof(*c));
        c->id=cpu;for(unsigned i=0;i<16;++i)c->r[i]=0xabc00000u+cpu*0x100u+i;
        c->r[13]=cpu?0x8000:0x3000;c->r[14]=cpu?0x6003:0x1700;c->r[15]=cpu?0x6000:0xfd0;
        c->known=cpu?0xe000:0xffff;c->cpsr=cpu?0x3f:0xdf;c->flags_known=cpu?IVN_V:0;
        c->banks[0]=(IvnBank){cpu?0x8010u:0x3020u,0x99887766,3,0xdeadbeef,0,cpu?0x7800u:0x3000u,cpu?0x8800u:0x3100u};
        c->banks[1]=(IvnBank){0xeeee0000,0xdddd0000,0,0xfedcba98,0,0,4};c->banks[2]=(IvnBank){0xcccc0000,0xbbbb0000,0,0x87654321,0,0,4};
        c->depth=2;c->frame_limit=8;c->blocked=cpu;c->halted=0;
        for(unsigned k=0;k<8;++k)c->frames[k]=(IvnFrame){cpu,cpu?0x6003u:0x1100u,31,cpu?0x8000u:0x3020u};
        c->steps=10+cpu;c->step_limit=c->steps+64;c->memory_ops=5+cpu;c->memory_limit=c->memory_ops+32;
        c->delay_used=3;c->delay_limit=100;c->deadline=cpu?1000:0;c->continuation=cpu?0x6002:0;}
    f.w.cpu[0].r[0]=0;f.w.cpu[0].r[4]=f.w.cpu[0].r[5]=f.w.cpu[0].r[6]=0;
    f.w.cpu[0].r[1]=f.w.cpu[0].r[7]=0x4000;f.w.cpu[0].r[8]=0xabcd;
    f.w.port_delay=(IvnPortDelaySite){1,1,0x6000,1,31,0xdf03,100};
    f.w.port_pending=(IvnPortDelayPending){1,2,0x8000,0x6003,0x3f,{{0}}};memcpy(f.w.port_pending.frames,f.w.cpu[1].frames,sizeof(f.w.port_pending.frames));
    f.w.ipc.known=IVALICE_IPC_KNOWN_ALL;f.w.ipc.event_limit=100;f.w.now=100;f.w.time_limit=164;f.w.turn_limit=114;
    f.w.quantum[0]=f.w.quantum[1]=quantum;f.w.external_quiescent=1;f.w.event_limit=IVN_MAX_EVENTS;
    for(unsigned i=0;i<256;++i)f.w.events[i]=(IvnEvent){91,92,93,94+i,95,96};
    for(unsigned i=0;i<512;++i)f.history[i]=(IvnEvent){IVN_IO_READ,0,0x1111,i,0x2222,99};
    f.journal=(IvnEventJournal){f.history,512,3};stack_words(pattern,re_seeds[0].saved_words);
    ok(ivn_prepare(&f.w));f.w.turns=50;f.w.remaining=remaining;
    f.bridge.cycles[0]=17;f.bridge.cycles[1]=29;f.bridge.compiled_instructions[0]=41;f.bridge.compiled_instructions[1]=47;
    f.bridge.path_hash[0]=0x12345678;f.bridge.path_hash[1]=0x87654321;
    /* Construction/teardown of invented fixtures, never a production repair. */
    g_cp15_class_ready=0;new_callbacks=identity_calls=lower_mode=break_timing_after_copy=0;
}
static void lower_fixture(void)
{
    lower_mode=1;put(0x1004,0xe8bd92ae);put(RE_PROLOGUE_PC,0xe92d52ae);
    f.profile.restore_mask=0x92ae;f.profile.word[1]=0xe8bd92ae;f.profile.prologue_word=0xe92d52ae;
    f.sites[1].word=0xe8bd92ae;f.sites[1].writes=0x32ae;f.sites[1].register_list=0x92ae;
}
static int event_equal(const IvnEvent *a,const IvnEvent *b)
{return a->kind==b->kind && a->cpu==b->cpu && a->pc==b->pc && a->a==b->a && a->b==b->b && a->time==b->time;}
typedef struct Component {IvnArmBridge *bridge;IvnEventJournal *journal;} Component;
static IvnResult component_step(IvnWorld *w,unsigned cpu,void *arg)
{Component *c=arg;if(cpu || w!=c->bridge->world)return IVN_INVALID;IvnResult z=ivn_arm_step(c->bridge,0);return z==IVN_OK?ivn_journal_drain(c->journal,w):z;}
static void semantic_vectors(void)
{
    const unsigned saved[7]={4,5,7,8,9,10,11};
    for(unsigned index=0;index<RE_VECTOR_COUNT;++index){const ReVector *v=re_vectors+index;const ReSeed *s=re_seeds+v->seed;
        setup(v->opaque_pattern,v->quantum,v->remaining);IvaliceNativeCpuContext *c=f.w.cpu;
        memcpy(c->r,s->r,sizeof(c->r));c->known=v->known_before;c->cpsr=v->cpsr;c->flags_known=v->flags_known;
        c->depth=s->depth;c->steps=s->steps;c->step_limit=UINT64_MAX;c->memory_ops=s->memory_ops;c->memory_limit=UINT64_MAX;
        f.w.now=s->now;f.w.time_limit=UINT64_MAX;f.w.turns=s->turns;f.w.turn_limit=UINT64_MAX;f.w.cpu[1].deadline=UINT64_MAX;
        stack_words(v->opaque_pattern,s->saved_words);f.journal.count=s->history_count;
        for(unsigned i=0;i<f.journal.count;++i)f.history[i].time=s->now-1;
        f.component_targets[0]=(IvnTarget){0,0x1000,0,31};f.component_targets[1]=(IvnTarget){0,0x1004,0,31};f.component_targets[2]=(IvnTarget){0,0x1100,0,31};
        f.component_targets[3]=(IvnTarget){1,0x6000,1,31};f.component_targets[4]=(IvnTarget){1,0x6002,1,31};f.w.targets=f.component_targets;f.w.target_count=5;
        mark(0x1000);mark(0x1004);f.bridge.bank[0]=f.package.bank[0];f.bridge.bank[1]=f.package.bank[1];
        f.bridge.cycles[0]=s->cycles;f.bridge.compiled_instructions[0]=s->compiled;f.bridge.path_hash[0]=s->path;
        ok(ivn_validate(&f.w));check(ivn_return_epilogue_flat_timing());
        IvnWorld expected;IvnArmBridge expected_bridge;IvnEvent expected_history[512];
        memcpy(&expected,&f.w,sizeof(expected));memcpy(&expected_bridge,&f.bridge,sizeof(expected_bridge));memcpy(expected_history,f.history,sizeof(expected_history));
        IvaliceNativeCpuContext *e=expected.cpu;e->r[0]=v->r0_after;
        for(unsigned i=0;i<7;++i)e->r[saved[i]]=v->restored_after[i];
        e->r[13]=0x3020;e->r[15]=0x1100;e->known=v->known_after;e->depth=v->depth_after;e->steps=v->steps_after;e->memory_ops=v->memory_after;
        expected.now=v->now_after;expected.turns=v->turns_after;expected.next_cpu=0;expected.remaining=v->remaining_after;
        IvnEvent event={IVN_RETURNED,0,0x1004,0x1100,v->event_depth,v->event_time};expected.events[0]=event;expected_history[s->history_count]=event;
        expected_bridge.active=0;expected_bridge.hooks=1;expected_bridge.memory_index=8;expected_bridge.opaque_restored=v->opaque_restored;
        expected_bridge.call_hooks=0;expected_bridge.site=f.sites+1;expected_bridge.cycles[0]=v->cycles_after;
        expected_bridge.compiled_instructions[0]=v->compiled_after;expected_bridge.path_hash[0]=v->path_after;
        uint8_t stack_before[256],state_before[256],permission_before[256];memcpy(stack_before,f.stack,256);memcpy(state_before,f.stack_state,256);memcpy(permission_before,f.stack_permissions,256);
        Component run={&f.bridge,&f.journal};const IvnNativeStep steps[2]={component_step,component_step};
        check(ivn_run_counted_to_stop(&f.w,steps,&run,0,0x1100)==IVN_DONE);
        check(new_callbacks==2);check(event_equal(f.w.events,expected.events));
        check(event_equal(f.history+s->history_count,expected_history+s->history_count));
        memcpy(expected.events,f.w.events,sizeof(IvnEvent));memcpy(expected_history+s->history_count,f.history+s->history_count,sizeof(IvnEvent));
        check(!memcmp(&f.w,&expected,sizeof(expected)));check(!memcmp(&f.bridge,&expected_bridge,sizeof(expected_bridge)));
        check(f.journal.count==v->journal_count_after);check(!memcmp(f.history,expected_history,sizeof(expected_history)));
        check(!memcmp(stack_before,f.stack,256) && !memcmp(state_before,f.stack_state,256) && !memcmp(permission_before,f.stack_permissions,256));
        check(ivn_checked_bus_inert() && ivn_return_epilogue_flat_timing());++semantic_cases;}
}
static void start(IvnStateCopy *a,IvnArmBridge *b,IvnReturnEpilogueInput **h)
{
    ok(ivn_state_copy(a,&f.w,&f.journal));memcpy(a->events,f.history,sizeof(f.history));
    *b=f.bridge;b->world=&a->world;ok(ivn_return_epilogue_profile(&f.package));
    IvnResult z=ivn_return_epilogue_produce_input(a,b,&f.package,h);
    if(z!=IVN_OK)fprintf(stderr,"RETURN_PRODUCER result=%s steps=%llu\n",ivn_result_name(z),(unsigned long long)a->world.cpu[0].steps);
    ok(z);check(*h!=NULL && !new_callbacks);
}
static void producer_vectors(void)
{
    static const unsigned schedules[13][3]={{1,0,0},{1,1,0},{2,0,1},{2,1,0},{2,2,1},
        {4,0,3},{4,1,0},{4,3,2},{4,4,3},{16,0,15},{16,1,0},{16,15,14},{16,16,15}};
    static const unsigned regs[2][7]={{4,5,7,8,9,10,11},{1,2,3,5,7,9,12}};
    static const uint32_t prefix[15]={0xfd0,0xfd4,0xfd8,0xfdc,0xfe4,0xfe8,0xfec,0xff0,0xffc,0x1240,0x1244,0x1248,0x124c,0x1250,0x1254};
    for(unsigned lower=0;lower<2;++lower)for(unsigned pattern=0;pattern<128;++pattern)for(unsigned schedule=0;schedule<13;++schedule){
        setup(pattern,schedules[schedule][0],schedules[schedule][1]);if(lower)lower_fixture();
        IvnStateCopy a={0};IvnArmBridge b;IvnReturnEpilogueInput *h=NULL;IvnReturnEpilogueWitness before,after;
        start(&a,&b,&h);ok(ivn_return_epilogue_observe(h,&f.package,&before));
        check(before.scalar.r[0]==0x80 && before.scalar.r[9]==0 && before.scalar.r[15]==0x1000);
        check(before.scalar.steps[0]==25 && before.scalar.memory[0]==6 && before.scalar.cycles[0]==32 && before.scalar.compiled[0]==56);
        check(before.scalar.now==115 && before.scalar.turns==65 && before.scalar.journal_count==5 && before.depth==2);
        uint32_t hash=0x12345678;for(unsigned i=0;i<15;++i)hash=(hash^prefix[i])*16777619u;
        check(before.scalar.path[0]==hash);
        check(ivn_return_epilogue_run(h,&f.package,&after)==IVN_DONE);check(new_callbacks==2);
        check(after.scalar.r[0]==0 && (after.scalar.known&1));uint32_t known=0xffff;
        for(unsigned i=0;i<7;++i){unsigned reg=regs[lower][i];unsigned opaque=(pattern>>i)&1u;
            check(after.scalar.r[reg]==(opaque?0:re_seeds[0].saved_words[i]));if(opaque)known&=~(1u<<reg);}
        check(after.scalar.known==known && after.scalar.r[13]==0x3020 && after.scalar.r[15]==0x1100 && after.depth==1);
        check(after.scalar.steps[0]==27 && after.scalar.memory[0]==14 && after.scalar.cycles[0]==42 && after.scalar.compiled[0]==58);
        check(after.scalar.now==117 && after.scalar.turns==67 && after.scalar.journal_count==6 && after.scalar.remaining==schedules[schedule][2]);
        check(after.scalar.cpsr==0x6000005f && after.scalar.flags_known==IVN_FLAGS);
        for(unsigned i=0;i<2;++i)hash=(hash^(0x1000+4*i))*16777619u;check(after.scalar.path[0]==hash);
        const IvnStateCopy *out=ivn_return_epilogue_actual(h);const IvnEvent *event=out->events+5;
        check(event->kind==IVN_RETURNED && event->cpu==0 && event->pc==0x1004 && event->a==0x1100 && event->b==2 && event->time==116);
        check(!memcmp(&out->world.cpu[1],&a.world.cpu[1],sizeof(IvaliceNativeCpuContext)));
        check(ivn_return_epilogue_run(h,&f.package,&after)==IVN_INVALID && new_callbacks==2);
        ivn_return_epilogue_input_release(h);ivn_state_release(&a);++producer_cases;
    }
}
static void padding_controls(void)
{
    const size_t begin=offsetof(IvnEvent,b)+sizeof(uint32_t),end=offsetof(IvnEvent,time);
    check(end>begin); /* Both currently targeted x86-64 ABIs have this gap. */
    for(unsigned test=0;test<17;++test){
        setup(0,4,3);IvnStateCopy a={0};IvnArmBridge b;IvnReturnEpilogueInput *h=NULL;IvnReturnEpilogueWitness witness;
        start(&a,&b,&h);check(ivn_return_epilogue_run(h,&f.package,&witness)==IVN_DONE);
        IvnStateCopy *out=(IvnStateCopy*)ivn_return_epilogue_actual(h);
        if(test==0){memset((uint8_t*)(out->events+5)+begin,0x13,end-begin);memset((uint8_t*)out->world.events+begin,0xec,end-begin);}
        else if(test<=12){IvnEvent *e=test<=6?out->events+5:out->world.events;unsigned field=(test-1)%6;
            switch(field){case 0:e->kind^=1;break;case 1:e->cpu^=1;break;case 2:e->pc^=4;break;
                case 3:e->a^=4;break;case 4:e->b^=1;break;default:e->time^=1;break;}}
        else if(test==13)((uint8_t*)out->events)[begin]^=1;
        else if(test==14)((uint8_t*)(out->events+6))[begin]^=1;
        else if(test==15)((uint8_t*)(out->world.events+1))[begin]^=1;
        else ((uint8_t*)out->world.cpu)[sizeof(IvaliceNativeCpuContext)-1]^=1;
        IvnResult z=ivn_return_epilogue_observe(h,&f.package,&witness);
        if(!test){ok(z);++padding_cases;}else {check(z!=IVN_OK);++rejects;}
        ivn_return_epilogue_input_release(h);ivn_state_release(&a);
    }
}
static void predispatch_controls(void)
{
    /* Mutate invented source inputs before the opaque factory. None may reach
     * either new callback, even when the existing verified prefix can run. */
    for(unsigned test=0;test<33;++test){
        setup(0,4,3);
        switch(test){
        case 0:g_cp15_class_ready=1;break;
        case 1:f.stack_state[0]=IVN_UNKNOWN;break;
        case 2:f.stack_state[0]=IVN_OPAQUE;break; /* mixed word */
        case 3:memset(f.stack_state+28,IVN_OPAQUE,4);break;
        case 4:f.stack[28]^=4;break;
        case 5:f.w.cpu[0].frames[1].tag^=4;break;
        case 6:f.w.cpu[0].frames[1].sp+=4;break;
        case 7:f.stack_permissions[0]=IVN_R;break;
        case 8:f.stack_permissions[0]|=IVN_X;break;
        case 9:f.maps[1].permissions=IVN_R;break;
        case 10:f.maps[5]=f.maps[1];f.w.map_count=6;break;
        case 11:f.w.cpu[0].r[13]+=1;break;
        case 12:f.w.cpu[0].known&=~0x2000u;break;
        case 13:f.w.cpu[0].depth=0;break;
        case 14:f.w.cpu[0].frames[1].cpu=1;break;
        case 15:f.w.cpu[0].frames[1].mode=18;break;
        case 16:f.w.cpu[0].step_limit=26;break;
        case 17:f.w.cpu[0].memory_limit=13;break;
        case 18:f.w.time_limit=116;break;
        case 19:f.w.turn_limit=66;break;
        case 20:f.w.cpu[1].deadline=117;break;
        case 21:f.bridge.cycles[0]=UINT64_MAX-25;break;
        case 22:f.bridge.compiled_instructions[0]=UINT64_MAX-16;break;
        case 23:put(0x1004,0xe8bd8fb1);break;
        case 24:put(RE_PROLOGUE_PC,0xe92d4fa0);break;
        case 25:put(RE_CALL_PC,RE_CALL_WORD^1u);break;
        case 26:f.code_state[0x1004-0xf00]=IVN_UNKNOWN;break;
        case 27:f.code_permissions[RE_CALL_PC-0xf00]=7;break;
        case 28:f.w.quantum[0]=17;break;
        case 29:f.w.ipc.master_enable[0]=1;break;
        case 30:f.journal.capacity=5;break;
        case 31:f.w.external_quiescent=0;break;
        default:f.profile.restore_mask|=1;break;
        }
        IvnStateCopy a={0};IvnArmBridge b=f.bridge;IvnReturnEpilogueInput *h=NULL;
        IvnResult z=ivn_state_copy(&a,&f.w,&f.journal);
        if(z==IVN_OK){memcpy(a.events,f.history,f.journal.capacity*sizeof(IvnEvent));b.world=&a.world;
            z=ivn_return_epilogue_produce_input(&a,&b,&f.package,&h);}
        check(z!=IVN_OK && h==NULL && !new_callbacks);
        if(test==0)check(g_cp15_class_ready==1 && !ivn_return_epilogue_flat_timing() && !identity_calls);
        ivn_return_epilogue_input_release(h);ivn_state_release(&a);++rejects;
    }
    /* A change to the actual linked classifier after construction must also
     * fail before dispatch and must never be repaired by the runtime. */
    setup(0,4,3);IvnStateCopy a={0};IvnArmBridge b;IvnReturnEpilogueInput *h=NULL;IvnReturnEpilogueWitness witness;
    start(&a,&b,&h);g_cp15_class_ready=1;
    check(ivn_return_epilogue_run(h,&f.package,&witness)!=IVN_DONE && !new_callbacks && g_cp15_class_ready==1);
    ivn_return_epilogue_input_release(h);ivn_state_release(&a);++rejects;
}
static void lifecycle_controls(void)
{
    for(unsigned test=0;test<9;++test){
        setup(0,4,3);IvnStateCopy a={0};IvnArmBridge b;IvnReturnEpilogueInput *h=NULL;IvnReturnEpilogueWitness witness;
        start(&a,&b,&h);IvnStateCopy *input=(IvnStateCopy*)ivn_return_epilogue_actual(h);
        switch(test){
        case 0:input->world.cpu[0].r[9]^=1;break;
        case 1:input->regions[1].bytes[0]^=1;break;
        case 2:input->events[0].a^=1;break;
        case 3:input->world.cpu[1].r[0]^=1;break;
        case 4:f.edges[0].to^=4;break;
        case 5:f.post_edges[0].to^=4;break;
        case 6:f.classification.destination=8;break;
        case 7:f.origin[20].pc^=4;break;
        default:break_timing_after_copy=1;break;
        }
        check(ivn_return_epilogue_run(h,&f.package,&witness)!=IVN_DONE);
        if(test==8){check(new_callbacks==1 && g_cp15_class_ready==1);
            check(ivn_return_epilogue_actual(h)==NULL && ivn_return_epilogue_bridge(h)==NULL);
            check(ivn_return_epilogue_observe(h,&f.package,&witness)==IVN_INVALID);
            check(ivn_return_epilogue_run(h,&f.package,&witness)==IVN_INVALID && new_callbacks==1);}
        else check(!new_callbacks);
        ivn_return_epilogue_input_release(h);ivn_state_release(&a);++rejects;
    }
}
static void alias_controls(void)
{
    for(unsigned test=0;test<18;++test){
        setup(0,4,3);IvnStateCopy a={0};IvnArmBridge b;IvnReturnEpilogueInput *h=NULL;IvnReturnEpilogueWitness witness;
        start(&a,&b,&h);const IvnStateCopy *input=ivn_return_epilogue_actual(h);
        void *out=NULL;
        switch(test){
        case 0:out=(void*)input;break;
        case 1:out=(void*)input->allocations;break;
        case 2:out=(void*)input->sizes;break;
        case 3:out=input->allocations[0];break;
        case 4:out=input->events;break;
        case 5:out=input->regions[0].bytes;break;
        case 6:out=(void*)&f.package;break;
        case 7:out=&f.profile;break;
        case 8:out=f.origin;break;
        case 9:out=&f.post_package;break;
        case 10:out=&f.post;break;
        case 11:out=&f.classification_package;break;
        case 12:out=&f.classification;break;
        case 13:out=f.older_bank;break;
        case 14:out=f.sites;break;
        case 15:out=f.post_sites;break;
        case 16:out=f.class_sites;break;
        default:out=f.older_sites;break;
        }
        Fixture *saved=malloc(sizeof(f));check(saved!=NULL);memcpy(saved,&f,sizeof(f));
        check(ivn_return_epilogue_observe(h,&f.package,(IvnReturnEpilogueWitness*)out)!=IVN_OK);
        check(!memcmp(saved,&f,sizeof(f)));ok(ivn_return_epilogue_observe(h,&f.package,&witness));
        check(ivn_return_epilogue_run(h,&f.package,(IvnReturnEpilogueWitness*)out)!=IVN_DONE && !new_callbacks);
        check(!memcmp(saved,&f,sizeof(f)));ok(ivn_return_epilogue_observe(h,&f.package,&witness));
        free(saved);ivn_return_epilogue_input_release(h);ivn_state_release(&a);++rejects;
    }
    /* Mutable incoming bridge overlaps the new metadata: reject before even
     * compiled-identity callbacks. This would miss the early gate if removed. */
    setup(0,4,3);IvnStateCopy a={0};ok(ivn_state_copy(&a,&f.w,&f.journal));memcpy(a.events,f.history,sizeof(f.history));
    IvnArmBridge b=f.bridge;b.world=&a.world;
    check(sizeof(b)<=sizeof(f.origin)-12*sizeof(IvnTarget));
    IvnArmBridge *aliased=(IvnArmBridge*)(void*)(f.origin+12);memcpy(aliased,&b,sizeof(b));
    Fixture *saved=malloc(sizeof(f));check(saved!=NULL);memcpy(saved,&f,sizeof(f));
    IvnReturnEpilogueInput *h=NULL;check(ivn_return_epilogue_produce_input(&a,aliased,&f.package,&h)!=IVN_OK);
    check(!h && !identity_calls && !new_callbacks && !memcmp(saved,&f,sizeof(f)));
    free(saved);ivn_state_release(&a);++rejects;
}
int main(void)
{
    semantic_vectors();
    producer_vectors();padding_controls();predispatch_controls();alias_controls();lifecycle_controls();
    printf("RETURN_EPILOGUE_PASS semantic=%u producer=%u padding=%u rejects=%u checks=%u\n",semantic_cases,producer_cases,padding_cases,rejects,checks);
    return 0;
}
