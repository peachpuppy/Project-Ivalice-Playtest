/* Authored fixture only; original inputs and original dispatch are absent. */
#include "ivalice_native_post_classification.h"
#include "ivalice_native_checked_bus.h"
#include "runtime_arm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fixtures/post-classification-v1/oracle.inc"
#include "fixtures/post-classification-v1/source.inc"
extern unsigned authored_cpu0_static(void),authored_cpu1_static(void);
extern const NdsDispatchEntry g_dispatch_authored_cpu0[];
extern const unsigned g_dispatch_authored_cpu0_len;
static unsigned assertions,positives,rejects;
static void check_at(int yes,unsigned line){++assertions;if(!yes){fprintf(stderr,"POST_MISMATCH line=%u\n",line);exit(2);}}
#define check(x) check_at((x),__LINE__)
#define ok(x) check((x)==IVN_OK)
static void fatal(const char *s){fprintf(stderr,"POST_NATIVE_REJECT %s\n",s);exit(86);}
typedef struct Fixture {
    IvnWorld w;IvnEventJournal j;IvnArmBridge bridge;
    IvnResultClassificationProfile old;IvnPostClassificationProfile profile;
    IvnResultClassificationPackage producer;IvnPostClassificationPackage package;
    IvnArmBank producer_witness[2];
    IvnArmSite older_sites[16],old_sites[16],sites[23];
    IvnArmEdge older_edges[64],old_edges[64];IvnTarget targets[6];
    IvnRegion region;IvnMap maps[4];IvnEvent history[512];
    uint8_t bytes[4096],state[4096],permissions[4096];
} Fixture;
static Fixture f;
static void (*function(uint32_t pc))(void)
{for(unsigned i=0;i<g_dispatch_authored_cpu0_len;++i)if(g_dispatch_authored_cpu0[i].addr==pc && !g_dispatch_authored_cpu0[i].thumb)return g_dispatch_authored_cpu0[i].fn;return NULL;}
static void put(uint32_t pc,uint32_t word)
{for(unsigned k=0;k<4;++k)f.bytes[pc-0x1000+k]=(uint8_t)(word>>(8*k));}
static void setup(unsigned path,uint32_t test,unsigned flags,unsigned mask)
{
    memset(&f,0,sizeof(f));memset(f.bytes,0xa5,sizeof(f.bytes));memset(f.state,IVN_KNOWN,sizeof(f.state));memset(f.permissions,IVN_R|IVN_W,sizeof(f.permissions));
    f.region=(IvnRegion){0x1000,4096,f.bytes,f.state,f.permissions};
    f.maps[0]=(IvnMap){0,0x1000,0x1000,4096,7};f.maps[1]=(IvnMap){1,0x6000,0x1600,4,7};
    f.maps[2]=(IvnMap){1,0x7800,0x1000,0x1000,7};
    f.w.regions=&f.region;f.w.region_count=1;f.w.maps=f.maps;f.w.map_count=3;
    for(unsigned i=0;i<25;++i)put(authored_words[i][0],authored_words[i][1]);put(0x1600,0x4770df03);
    f.old=(IvnResultClassificationProfile){1,0x1000,6,{0x1008,0x1018},{0xe3590000,0xe3580000},{NULL,NULL},{authored_cpu0_static,authored_cpu1_static}};
    f.old.function[0]=function(0x1000);f.old.function[1]=function(0x1004);
    f.old_sites[0]=(IvnArmSite){0x1000,0xe1b06000,1,64,0,IVNA_DATA,0,f.old.function[0],0};
    f.old_sites[1]=(IvnArmSite){0x1004,0x1a000003,0,0,IVN_Z,IVNA_BRANCH,0,f.old.function[1],0};
    f.old_sites[2]=(IvnArmSite){0x1008,0xe3590000,0,0,0,IVNA_DATA,0,NULL,0};
    f.old_sites[3]=(IvnArmSite){0x1018,0xe3580000,0,0,0,IVNA_DATA,0,NULL,0};
    f.old_edges[0]=(IvnArmEdge){0x1000,0x1004};f.old_edges[1]=(IvnArmEdge){0x1004,0x1008};f.old_edges[2]=(IvnArmEdge){0x1004,0x1018};
    for(unsigned i=0;i<4;++i){f.targets[i]=(IvnTarget){0,f.old_sites[i].pc,0,31};memset(f.permissions+f.old_sites[i].pc-0x1000,IVN_R|IVN_X,4);}
    f.targets[4]=(IvnTarget){1,0x6000,1,31};f.targets[5]=(IvnTarget){1,0x6002,1,31};memset(f.permissions+0x600,IVN_R|IVN_X,4);
    f.w.targets=f.targets;f.w.target_count=6;f.profile.version=1;
    for(unsigned i=0;i<21;++i){f.profile.pc[i]=authored_roles[i][0];f.profile.word[i]=authored_roles[i][1];
        f.profile.function[i]=function(f.profile.pc[i]);f.sites[i]=authored_sites[i];f.sites[i].fn=f.profile.function[i];check(f.sites[i].fn!=NULL);}
    f.profile.stop[0]=0x1010;f.profile.stop[1]=0x1030;f.profile.stop_word[0]=0xe12fff39;f.profile.stop_word[1]=0xe1a00006;
    for(unsigned i=0;i<2;++i){check(!function(f.profile.stop[i]));f.sites[21+i]=(IvnArmSite){f.profile.stop[i],f.profile.stop_word[i],0,0,0,IVNA_DATA,0,NULL,0};}
    f.profile.test[0]=9;f.profile.test[1]=8;f.profile.restore=10;f.profile.store_base=7;f.profile.store_value=11;f.profile.status=2;f.profile.temp=3;
    f.profile.compiled_cpu[0]=authored_cpu0_static;f.profile.compiled_cpu[1]=authored_cpu1_static;
    for(unsigned c=0;c<2;++c){IvaliceNativeCpuContext *v=f.w.cpu+c;v->id=c;v->known=c?0xe000:0xefff;
        for(unsigned r=0;r<16;++r)v->r[r]=0xabc00000+0x100*c+r;
        v->r[13]=c?0x8000:0x1800;v->r[14]=c?0x6003:0x1700;v->r[15]=c?0x6000:0x1000;
        v->cpsr=c?0x3f:(flags<<28)|0xdf;v->flags_known=c?IVN_V:(flags&3u)<<28;
        v->banks[0]=(IvnBank){v->r[13]+16,0x99887766,3,0xdeadbeef,0,c?0x7800u:0x1700u,c?0x8800u:0x2000u};
        v->banks[1]=(IvnBank){0xeeee0000,0xdddd0000,0,0xfedcba98,0,0,4};v->banks[2]=(IvnBank){0xcccc0000,0xbbbb0000,0,0x87654321,0,0,4};
        v->depth=2;v->frame_limit=8;for(unsigned k=0;k<8;++k)v->frames[k]=(IvnFrame){c,0x1700+4*k,31,v->r[13]+4*k};
        v->steps=10+c;v->step_limit=v->steps+32;v->memory_ops=5+c;v->memory_limit=v->memory_ops+1;v->delay_used=3;v->delay_limit=100;}
    f.w.cpu[0].r[0]=path<3?0:1;f.w.cpu[0].r[1]=f.w.cpu[0].r[7]=0x1504;
    f.w.cpu[0].r[9]=path==0?test:0;f.w.cpu[0].r[8]=(path==1 || path==3)?test:0;
    f.w.cpu[0].r[10]=mask;f.w.cpu[0].r[11]=0x7654abcd;
    f.w.cpu[1].blocked=1;f.w.cpu[1].deadline=1000;f.w.cpu[1].continuation=0x6002;
    f.w.port_delay=(IvnPortDelaySite){1,1,0x6000,1,31,0xdf03,100};
    f.w.port_pending=(IvnPortDelayPending){1,2,0x8000,0x6003,0x3f,{{0}}};memcpy(f.w.port_pending.frames,f.w.cpu[1].frames,sizeof(f.w.port_pending.frames));
    f.w.ipc.known=IVALICE_IPC_KNOWN_ALL;f.w.ipc.event_limit=100;f.w.now=100;f.w.time_limit=132;f.w.turn_limit=82;
    f.w.quantum[0]=f.w.quantum[1]=4;f.w.external_quiescent=1;f.w.event_limit=IVN_MAX_EVENTS;
    for(unsigned i=0;i<IVN_MAX_EVENTS;++i)f.w.events[i]=(IvnEvent){91,92,93,94+i,95,96};
    for(unsigned i=0;i<512;++i)f.history[i]=(IvnEvent){IVN_IO_READ,0,0x1111,i,0x2222,99};
    f.j=(IvnEventJournal){f.history,512,3};ok(ivn_prepare(&f.w));f.w.turns=50;f.w.remaining=3;
    f.bridge.world=&f.w;f.bridge.reject=fatal;
    f.bridge.bank[0]=(IvnArmBank){0,authored_cpu0_static,f.old_sites,4,f.old_edges,3};f.bridge.bank[1]=(IvnArmBank){1,authored_cpu1_static,NULL,0,NULL,0};
    f.bridge.cycles[0]=17;f.bridge.cycles[1]=29;f.bridge.compiled_instructions[0]=41;f.bridge.compiled_instructions[1]=47;
    f.bridge.path_hash[0]=0x12345678;f.bridge.path_hash[1]=0x87654321;
    f.producer_witness[0]=f.bridge.bank[0];f.producer_witness[1]=f.bridge.bank[1];
    memcpy(f.older_sites,f.old_sites,4*sizeof(IvnArmSite));memcpy(f.older_edges,f.old_edges,3*sizeof(IvnArmEdge));
    f.older_sites[0].fn=NULL;f.older_sites[0].reads=f.older_sites[0].writes=0;
    f.producer_witness[0].sites=f.older_sites;f.producer_witness[0].edges=f.older_edges;
    check(f.producer_witness[0].sites!=f.bridge.bank[0].sites && f.bridge.bank[0].sites!=f.sites);
    f.producer=(IvnResultClassificationPackage){&f.old,f.targets,6,f.producer_witness,{f.bridge.bank[0],f.bridge.bank[1]}};
    f.package=(IvnPostClassificationPackage){&f.profile,&f.producer,f.targets,6,
        {{0,authored_cpu0_static,f.sites,23,authored_edges,23},{1,authored_cpu1_static,NULL,0,NULL,0}}};
}
static void start(IvnStateCopy *a,IvnArmBridge *b,IvnPostClassificationInput *h)
{ok(ivn_state_copy(a,&f.w,&f.j));memcpy(a->events,f.history,sizeof(f.history));*b=f.bridge;b->world=&a->world;
    ok(ivn_post_classification_profile(&f.package));
    ok(ivn_result_classification_preflight(&a->world,&a->journal,b,&f.old));
    IvnResult produced=ivn_post_classification_produce_input(a,b,&f.package,h);
    if(produced!=IVN_OK)fprintf(stderr,"POST_PRODUCE result=%s steps=%llu\n",ivn_result_name(produced),(unsigned long long)a->world.cpu[0].steps);
    ok(produced);check(h->bridge.world==&h->state.world);
    check(h->witness.r[15]==(f.w.cpu[0].r[0]?0x1018u:0x1008u));check(h->witness.flags_known==(f.w.cpu[0].flags_known|IVN_N|IVN_Z));}
static void admission_witness(const IvnStateCopy *a,const IvnArmBridge *b,const IvnPostClassificationInput *h)
{
    /* Independent literal fixture union/physical spans, not admission helpers. */
    static const uint32_t pc[]={0x1000,0x1004,0x1008,0x1018,0x6000,0x6002,
        0x100c,0x1014,0x101c,0x1020,0x1024,0x1028,0x102c,
        0x1100,0x1104,0x1108,0x110c,0x1110,0x1114,
        0x1140,0x1144,0x1148,0x114c,0x1150,0x1154,0x1010,0x1030};
    IvnStateCopy expected={0};ok(ivn_state_copy(&expected,&h->state.world,&h->state.journal));
    memcpy(expected.events,h->state.events,h->state.journal_capacity*sizeof(IvnEvent));
    free(expected.targets);expected.targets=malloc(27*sizeof(IvnTarget));check(expected.targets!=NULL);
    expected.world.targets=expected.targets;expected.world.target_count=expected.target_count=27;
    for(unsigned i=0;i<27;++i){expected.targets[i]=(IvnTarget){i==4 || i==5,pc[i],i==4 || i==5,31};
        if(i!=4 && i!=5)memset(expected.regions[0].permissions+pc[i]-0x1000,IVN_R|IVN_X,4);}
    ok(ivn_state_equal(&a->world,&a->journal,&expected.world,&expected.journal));
    check(!memcmp(a->events,expected.events,a->journal_capacity*sizeof(IvnEvent)) &&
        !memcmp(a->world.events,expected.world.events,sizeof(a->world.events)));
    IvnArmBridge allowed=h->bridge;allowed.world=b->world;allowed.bank[0]=f.package.bank[0];allowed.bank[1]=f.package.bank[1];
    check(!memcmp(b,&allowed,sizeof(allowed)));ivn_state_release(&expected);
}
static void positive(unsigned path,unsigned flags,uint32_t test,unsigned mask,unsigned differences,unsigned state)
{
    setup(path,test,flags,mask);uint8_t lo=0xcd,hi=0xab;
    f.bytes[0x508]=differences==0?lo:(uint8_t)(lo^1);f.bytes[0x509]=differences<2?hi:(uint8_t)(hi^1);
    f.state[0x508]=(uint8_t)state;f.state[0x509]=(uint8_t)((state+1)%4);
    IvnStateCopy a={0};IvnArmBridge b;IvnPostClassificationInput h={0};start(&a,&b,&h);
    IvnPostClassificationWitness capture={0},exit_witness={0};ok(ivn_post_classification_observe(&a,&b,&h,&f.package,&capture));
    check(capture.r[15]==h.witness.r[15] && capture.now==h.witness.now && capture.flags_known==h.witness.flags_known);
    IvnResult admission=ivn_post_classification_admit(&a,&b,&f.package,&h);
    if(admission!=IVN_OK)fprintf(stderr,"POST_ADMIT %s path=%u\n",ivn_result_name(admission),path);
    ok(admission);
    admission_witness(&a,&b,&h);
    check(ivn_post_classification_run(&a,&b,&f.package,&h,&exit_witness)==IVN_DONE);
    unsigned row=path==0?0:path==1?4:path==2?3:path==3?2:1;
    const uint32_t *oracle=post_path_oracle[row];check(b.cycles[0]==oracle[1] && b.compiled_instructions[0]==oracle[2] && b.path_hash[0]==oracle[3]);
    check(exit_witness.stage==1 && a.world.cpu[0].steps==12+oracle[0] && a.world.now==102+oracle[0] && a.world.turns==52+oracle[0]);
    uint32_t expected_flags=0;for(unsigned i=0;i<5;++i)if(post_compare_oracle[i][0]==(path==0 || path==1 || path==3?test:0))expected_flags=post_compare_oracle[i][1];
    check((a.world.cpu[0].cpsr&IVN_FLAGS)==expected_flags && a.world.cpu[0].flags_known==IVN_FLAGS);
    if(path==1 || path==2){check(a.regions[0].bytes[0x508]==lo && a.regions[0].bytes[0x509]==hi);
        check(a.regions[0].state[0x508]==IVN_KNOWN && a.regions[0].state[0x509]==IVN_KNOWN);}
    else{check(a.regions[0].state[0x508]==state && a.regions[0].state[0x509]==(state+1)%4);}
    check(h.state.world.now==102 && h.bridge.cycles[0]==19 && f.bridge.cycles[0]==17);
    check(a.journal.count==(path?5u:3u) && exit_witness.r[15]==(path?0x1030u:0x1010u));
    if(path){unsigned call=(path==1 || path==3)?0x1024:0x102c;uint32_t ret=call+4;
        check(a.world.cpu[0].r[14]==ret && a.world.cpu[0].frames[2].tag==ret && a.world.cpu[0].depth==2);
        check(a.world.cpu[0].r[2]==((h.state.world.cpu[0].cpsr&~IVN_FLAGS)|expected_flags));
        check((a.world.cpu[0].cpsr&255)==((0xdfu&~(path==1 || path==3?0xc0u:0x80u))|mask));}
    ++positives;ivn_post_classification_input_release(&h);ivn_state_release(&a);
}
static void controls(void)
{
    for(unsigned fault=0;fault<24;++fault){setup(1,1,9,0xc0);IvnStateCopy a={0},saved={0};IvnArmBridge b;IvnPostClassificationInput h={0};
        if(fault==0)f.w.cpu[0].known&=~(1u<<7);
        if(fault==1)f.w.cpu[0].r[7]=f.w.cpu[0].r[1]=0x1505;
        if(fault==2)f.w.cpu[0].r[10]=0x100;
        if(fault==3)f.w.cpu[0].r[1]^=2;
        if(fault==4)f.permissions[0x508]|=IVN_X;
        if(fault==5)f.state[0x504]=IVN_UNKNOWN;
        if(fault==6)f.w.cpu[0].memory_limit=f.w.cpu[0].memory_ops;
        if(fault==7)f.w.cpu[0].frame_limit=f.w.cpu[0].depth;
        if(fault==8)f.j.count=511;
        if(fault==9)f.w.cpu[1].deadline=116;
        if(fault==10)f.w.time_limit=115;
        if(fault==11)f.w.turn_limit=65;
        if(fault==12)f.w.cpu[0].step_limit=25;
        if(fault==13)f.bridge.cycles[0]=UINT64_MAX-16;
        if(fault==22)f.maps[0].permissions=IVN_R|IVN_X;
        if(fault==23){f.maps[3]=(IvnMap){0,0x0400017c,0x1504,6,7};f.w.map_count=4;f.w.cpu[0].r[1]=f.w.cpu[0].r[7]=0x0400017c;}
        start(&a,&b,&h);
        if(fault==14)h.bridge.cycles[0]--;
        if(fault==15)a.events[511].a^=1;
        if(fault==16)a.world.cpu[1].frames[7].sp^=4;
        if(fault==17)f.profile.word[IVNP_BOTH_MSR]^=1;
        if(fault==18)f.sites[21].fn=f.profile.function[0];
        if(fault==19)f.sites[IVNP_BOTH_MRS].flags_required=IVN_N|IVN_Z;
        if(fault==20)f.profile.function[IVNP_STORE]=f.profile.function[IVNP_COPY_MASK];
        if(fault==21)a.journal.capacity=256;
        if(fault!=21){ok(ivn_state_copy(&saved,&a.world,&a.journal));memcpy(saved.events,a.events,a.journal_capacity*sizeof(IvnEvent));}
        IvnArmBridge before=b;uint64_t steps=a.world.cpu[0].steps;
        IvnResult z=ivn_post_classification_admit(&a,&b,&f.package,&h);
        if(z==IVN_OK)fprintf(stderr,"POST_ACCEPTED_FAULT %u\n",fault);
        check(z!=IVN_OK && a.world.cpu[0].steps==steps && !memcmp(&b,&before,sizeof(b)));
        if(fault!=21){ok(ivn_state_equal(&a.world,&a.journal,&saved.world,&saved.journal));check(!memcmp(a.events,saved.events,a.journal_capacity*sizeof(IvnEvent)));}
        if(fault==21)a.journal.capacity=512;
        ++rejects;ivn_state_release(&saved);ivn_post_classification_input_release(&h);ivn_state_release(&a);}
    setup(1,1,0,0xc0);IvnStateCopy a={0};IvnArmBridge b;IvnPostClassificationInput h={0};start(&a,&b,&h);
    check(ivn_post_classification_observe(&a,&b,&h,&f.package,&h.witness)!=IVN_OK);
    check(ivn_post_classification_observe(&a,&b,&h,&f.package,(IvnPostClassificationWitness*)a.events)!=IVN_OK);
    check(ivn_post_classification_observe(&a,&b,&h,&f.package,(IvnPostClassificationWitness*)&b)!=IVN_OK);
    uint8_t dummy=0;g_busf_wram_hi[1].data=&dummy;IvnArmBridge before=b;
    check(ivn_post_classification_admit(&a,&b,&f.package,&h)!=IVN_OK && g_busf_wram_hi[1].data==&dummy && !memcmp(&b,&before,sizeof(b)));
    g_busf_wram_hi[1].data=NULL;rejects+=4;ivn_post_classification_input_release(&h);ivn_state_release(&a);
    for(unsigned fault=0;fault<12;++fault){setup(1,1,0,0xc0);memset(&a,0,sizeof(a));memset(&h,0,sizeof(h));start(&a,&b,&h);
        ok(ivn_post_classification_admit(&a,&b,&f.package,&h));IvnPostClassificationWitness out={0},*output=&out;
        if(fault==0)output=&h.witness;
        if(fault==1)output=(IvnPostClassificationWitness*)h.state.events;
        if(fault==2)output=(IvnPostClassificationWitness*)a.regions[0].state;
        if(fault==3)output=(IvnPostClassificationWitness*)&f.profile;
        if(fault==4)b.path_hash[0]^=1;
        if(fault==5)h.state.events[511].b^=1;
        if(fault==6)a.world.cpu[0].frames[7].sp^=4;
        if(fault==7)a.regions[0].bytes[0x14]^=1;
        if(fault==8)a.world.cpu[0].flags_known^=IVN_V;
        if(fault==9)b.exchange_old^=1;
        if(fault==10)b.cycles[1]^=1;
        if(fault==11)g_busf_main.data=&dummy;
        IvnArmBridge entry=b;uint64_t before_steps=a.world.cpu[0].steps;uint32_t before_lo=a.regions[0].bytes[0x508];
        check(ivn_post_classification_run(&a,&b,&f.package,&h,output)!=IVN_DONE);
        check(a.world.cpu[0].steps==before_steps && a.regions[0].bytes[0x508]==before_lo && !memcmp(&b,&entry,sizeof(b)));
        if(fault==11){check(g_busf_main.data==&dummy);g_busf_main.data=NULL;}
        ++rejects;ivn_post_classification_input_release(&h);ivn_state_release(&a);}
    /* Owner bookkeeping and both ends of every canary allocation are protected
     * output spans, beyond the world/backing/journal views. No bad pointer is
     * dereferenced: each API must reject the overlap before any output write. */
    for(unsigned api=0;api<3;++api)for(unsigned alias=0;alias<(api==0?7u:12u);++alias){
        setup(1,1,0,0xc0);memset(&a,0,sizeof(a));memset(&h,0,sizeof(h));
        ok(ivn_state_copy(&a,&f.w,&f.j));memcpy(a.events,f.history,sizeof(f.history));b=f.bridge;b.world=&a.world;
        if(api!=0)ok(ivn_post_classification_produce_input(&a,&b,&f.package,&h));
        if(api==2)ok(ivn_post_classification_admit(&a,&b,&f.package,&h));
        void *output=alias==0?(void*)&a.regions:alias==1?(void*)a.allocations:alias==2?(void*)a.sizes:
            alias==3?(void*)a.allocations[0]:alias==4?(void*)(a.regions[0].bytes+a.regions[0].size):
            alias==5?(void*)a.allocations[1]:alias==6?(void*)(a.regions[0].permissions+a.regions[0].size):
            alias==7?(void*)&h.state.regions:alias==8?(void*)h.state.allocations:alias==9?(void*)h.state.sizes:
            alias==10?(void*)h.state.allocations[0]:(void*)(h.state.regions[0].bytes+h.state.regions[0].size);
        IvnStateCopy owner=a;IvnArmBridge entry=b;uint8_t *allocations[3];memcpy(allocations,a.allocations,sizeof(allocations));uint32_t size=a.sizes[0];
        IvnResult z=api==0?ivn_post_classification_produce_input(&a,&b,&f.package,(IvnPostClassificationInput*)output):
            api==1?ivn_post_classification_observe(&a,&b,&h,&f.package,(IvnPostClassificationWitness*)output):
                ivn_post_classification_run(&a,&b,&f.package,&h,(IvnPostClassificationWitness*)output);
        check(z!=IVN_OK && z!=IVN_DONE && !memcmp(&owner,&a,sizeof(a)) && !memcmp(&entry,&b,sizeof(b)));
        check(!memcmp(allocations,a.allocations,sizeof(allocations)) && a.sizes[0]==size);ok(ivn_state_guards(&a));
        ++rejects;ivn_post_classification_input_release(&h);ivn_state_release(&a);}
    for(unsigned table=0;table<6;++table){setup(1,1,0,0xc0);memset(&a,0,sizeof(a));memset(&h,0,sizeof(h));start(&a,&b,&h);
        ok(ivn_post_classification_admit(&a,&b,&f.package,&h));
        void *output=table==0?(void*)f.older_sites:table==1?(void*)f.older_edges:
            table==2?(void*)f.old_sites:table==3?(void*)f.old_edges:table==4?(void*)f.sites:(void*)authored_edges;
        IvnArmBridge entry=b;uint64_t original=a.world.cpu[0].steps;Fixture fixture_before=f;
        check(ivn_post_classification_run(&a,&b,&f.package,&h,(IvnPostClassificationWitness*)output)==IVN_INVALID);
        check(a.world.cpu[0].steps==original && !memcmp(&b,&entry,sizeof(b)) && !memcmp(&f,&fixture_before,sizeof(f)));
        ++rejects;ivn_post_classification_input_release(&h);ivn_state_release(&a);}
    setup(1,1,0,0xc0);memset(&a,0,sizeof(a));memset(&h,0,sizeof(h));ok(ivn_state_copy(&a,&f.w,&f.j));
    memcpy(a.events,f.history,sizeof(f.history));b=f.bridge;b.world=&a.world;h.state.count=1;
    uint64_t original_steps=a.world.cpu[0].steps;IvnArmBridge producer=b;
    check(ivn_post_classification_produce_input(&a,&b,&f.package,&h)==IVN_INVALID);
    check(a.world.cpu[0].steps==original_steps && !memcmp(&b,&producer,sizeof(b)) && h.state.count==1);
    h.state.count=0;++rejects;ivn_state_release(&a);
}
int main(void)
{
    for(unsigned flags=0;flags<16;++flags)for(unsigned state=0;state<4;++state)for(unsigned diff=0;diff<3;++diff)
        for(unsigned path=0;path<5;++path)for(unsigned value=1;value<5;++value){
            unsigned masks=path==1 || path==3?4:2;
            for(unsigned mask=0;mask<masks;++mask)positive(path,flags,post_compare_oracle[value][0],mask==0?0:mask==1?0x80:mask==2?0x40:0xc0,diff,state);}
    controls();printf("POST_CLASSIFICATION_PASS positives=%u rejects=%u assertions=%u original_execution=0 peer_retirements=0\n",positives,rejects,assertions);return 0;
}
