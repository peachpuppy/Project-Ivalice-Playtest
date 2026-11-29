/* Independent expectations: EXMEM_STAGE_CASES.md. Compiled authored C only. */
#include "ivalice_native_exmem_stage.h"
#include "ivalice_native_exmem_extension.h"
#include "ivalice_native_arm_bridge.h"
#include "runtime_arm.h"
#include "exmem_stage_identity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef AUTHORED_RECORD_CLEAR
#include "ivalice_native_continuation.h"
static unsigned record_mode,record_active,record_seen;
static const char* record_fault="none";
#endif
#define BASE 0x02010000u
#define ALIAS 0x02410000u
#define SIZE 2048u
#define CHECKPOINT (BASE+736)
#define STOP (BASE+768)
static unsigned assertions,controls;
static void check_line(int yes,unsigned line) {
    ++assertions;if(!yes){fprintf(stderr,"EXMEM_STAGE_MISMATCH line=%u\n",line);exit(2);}
}
#define check(x) check_line(!!(x),__LINE__)
static void ok_line(IvnResult z,unsigned line) {
    if(z!=IVN_OK){fprintf(stderr,"EXMEM_STAGE_RESULT line=%u result=%s\n",line,ivn_result_name(z));exit(2);}
}
#define ok(z) ok_line((z),__LINE__)
static void reject(const char* s){
#ifdef AUTHORED_RECORD_CLEAR
    if(record_active){fprintf(stderr,"RECORD_CLEAR_REJECT control=%s reason=%s\n",record_fault,s);exit(86);}
#endif
    fprintf(stderr,"EXMEM_STAGE_REJECT %s\n",s);exit(86);
}
extern const NdsDispatchEntry g_dispatch_authored_cpu0[],g_dispatch_authored_cpu1[];
extern const unsigned g_dispatch_authored_cpu0_len,g_dispatch_authored_cpu1_len;
unsigned stage0_static(void),stage1_static(void);
const char *stage0_bank_sha256(void),*stage1_bank_sha256(void),*stage0_site_sha256(void),*stage1_site_sha256(void);
static const struct {uint32_t offset,word,reads,writes,flags,kind,registers,owner,thumb;} rec[]={
#include "exmem_stage_metadata.inc"
};
static IvnArmSite sites[2][192];static IvnArmEdge edges[256];static IvnTarget targets[384];
static IvnWorld seed;static IvnArmBridge bridge_seed;
static uint8_t bytes[SIZE],state[SIZE],perms[SIZE];static IvnRegion region;static IvnMap maps[4];
static IvnEvent seed_events[512];static IvnEventJournal seed_history;
static const uint32_t words[8]={0xe1d210b0,0xe3811b02,0xe3a0602a,0xe3a07009,0xe1c210b0,0xe1d210b0,0xe3811080,0xe1c210b0};
static const uint32_t views[4][2]={{0,0x7f},{0xa093,0xa0e4},{0x4855,0x482a},{0xe8ff,0xe881}};
static void put32(uint8_t* p,unsigned v){for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(v>>(i*8));}
static void setup(unsigned input) {
    memset(&seed,0,sizeof(seed));memset(&bridge_seed,0,sizeof(bridge_seed));
    memset(bytes,0xa5,SIZE);memset(state,IVN_KNOWN,SIZE);memset(perms,IVN_R|IVN_W,SIZE);
    FILE* f=fopen(STAGE_IMAGE,"rb");check(f!=NULL);check(fread(bytes,1,1024,f)==1024 && fgetc(f)==EOF);fclose(f);
    memset(state+1024,IVN_UNKNOWN,4);state[1850]=IVN_OPAQUE;state[1900]=IVN_UNKNOWN;
    region=(IvnRegion){0x1000,SIZE,bytes,state,perms};
    seed.regions=&region;seed.region_count=1;seed.maps=maps;seed.map_count=4;seed.targets=targets;
    seed.target_count=2*(sizeof(rec)/sizeof(rec[0]));check(seed.target_count<=384);
    seed.now=1000;seed.time_limit=5098;seed.turn_limit=4798;seed.event_limit=8;
    seed.quantum[0]=seed.quantum[1]=1;seed.external_quiescent=1;
    seed.ipc.known=IVALICE_IPC_KNOWN_ALL;seed.ipc.event_limit=999;seed.ipc.events=23;
    seed.ipc.count[0]=seed.ipc.count[1]=1;seed.ipc.queue[0][0]=0x17;seed.ipc.queue[1][0]=0x19;
    seed.ipc.control[0]=0x8400;seed.ipc.control[1]=0x8000;
    seed.ipc.interrupt_flags[0]=0x100;seed.ipc.interrupt_flags[1]=0x200;
    seed.port_delay=(IvnPortDelaySite){1,1,BASE+160,1,31,0xdf03,1024};
    size_t count=sizeof(rec)/sizeof(rec[0]);
    size_t edge_count=count;
    for(size_t i=0;i<count;++i) {
        unsigned p=rec[i].offset,to=p+(rec[i].thumb?2:4);
        if(!p)to=256;else if(p==16)to=64;else if(p==140)to=160;else if(p==162)to=20;
        edges[i]=(IvnArmEdge){BASE+p,BASE+to};
    }
#ifdef AUTHORED_RECORD_CLEAR
    seed.event_limit=IVN_MAX_EVENTS;
    for(size_t i=0;i<count;++i) {
        unsigned from=rec[i].offset,to=from+4;
        switch(from) {
        case 768:to=800;break;case 808:to=832;break;case 856:to=932;break;
        case 888:to=952;break;case 896:to=772;break;case 948:to=860;break;case 972:to=892;break;
        }
        if(from>=768)edges[i]=(IvnArmEdge){BASE+from,BASE+to};
    }
    edges[edge_count++]=(IvnArmEdge){BASE+844,BASE+772};
#endif
    for(unsigned c=0;c<2;++c) {
        maps[c*2]=(IvnMap){c,BASE,0x1000,SIZE,7};maps[c*2+1]=(IvnMap){c,ALIAS,0x1000,SIZE,7};
        IvaliceNativeCpuContext* p=seed.cpu+c;p->id=c;p->known=0xffff&~(1u<<11);p->flags_known=IVN_Z;
        p->cpsr=0xdf|IVN_C|IVN_V; /* C/V raw bits unavailable, never consumed. */
        for(unsigned r=0;r<16;++r)p->r[r]=0x12340000+c*0x100+r;
        p->r[0]=1024;p->r[2]=IVALICE_EXMEM_ADDRESS;p->r[4]=input;p->r[7]=(BASE+160)|1;
        p->r[8]=BASE+1024;p->r[10]=ALIAS+1024;p->r[13]=BASE+1280+c*384;
#ifdef AUTHORED_RECORD_CLEAR
        if(!c){p->r[0]=input+(record_mode==2);p->r[9]=0;}
#endif
        p->r[14]=BASE+(c?20:4);p->r[15]=BASE+(c?16:0);
        p->known&=~(1u<<(c?5:1));
#ifdef AUTHORED_CLEAR_MATERIALIZER
        if(!c)p->known|=1u<<11; /* This new authored profile requires all16 known. */
#endif
        unsigned low=BASE+1152+c*384;
        p->banks[0]=(IvnBank){p->r[13],p->r[14],3,0x12345678,0,low,low+256};
        p->banks[1]=(IvnBank){low+320,0x8899,1,0x87654321,0,low+256,low+320};
        p->banks[2]=(IvnBank){low+384,0xaabb,3,0x11223344,1,low+320,low+384};
        p->depth=2;p->frame_limit=5;
        for(unsigned i=0;i<2;++i)p->frames[i]=(IvnFrame){c,p->r[14],31,p->r[13]};
        p->frames[7]=(IvnFrame){77,88,99,111}; /* Inactive raw storage preserved. */
        p->steps=c?20:10;p->step_limit=p->steps+4097;p->memory_ops=c?9:7;p->memory_limit=p->memory_ops+4096;
        p->delay_used=c?7:3;p->delay_limit=c?1031:100;
        for(size_t i=0;i<count;++i) {
            void(*fn)(void)=NULL;
            const NdsDispatchEntry* table=c?g_dispatch_authored_cpu1:g_dispatch_authored_cpu0;
            unsigned length=c?g_dispatch_authored_cpu1_len:g_dispatch_authored_cpu0_len;
            for(unsigned k=0;k<length;++k)if(table[k].addr==BASE+rec[i].owner && table[k].thumb==rec[i].thumb)fn=table[k].fn;
            check(rec[i].offset==4 || rec[i].offset==20 || rec[i].offset==768 || rec[i].offset==772 || fn!=NULL);
            sites[c][i]=(IvnArmSite){BASE+rec[i].offset,rec[i].word,rec[i].reads,rec[i].writes,
                rec[i].flags,rec[i].kind,rec[i].registers,fn,rec[i].thumb};
            targets[c*count+i]=(IvnTarget){c,BASE+rec[i].offset,rec[i].thumb,31};
        }
        bridge_seed.bank[c]=(IvnArmBank){c,c?stage1_static:stage0_static,sites[c],count,edges,edge_count};
    }
    bridge_seed.world=&seed;bridge_seed.reject=reject;
    bridge_seed.compiled_bank_sha256[0]=stage0_bank_sha256;bridge_seed.compiled_bank_sha256[1]=stage1_bank_sha256;
    bridge_seed.compiled_site_sha256[0]=stage0_site_sha256;bridge_seed.compiled_site_sha256[1]=stage1_site_sha256;
    bridge_seed.port_bank_sha256=STAGE_BANK_SHA256;bridge_seed.port_site_sha256=STAGE_SITE_SHA256;bridge_seed.port_pc_convention=1;
    ok(ivn_prepare(&seed));seed.turns=700;
    seed_history=(IvnEventJournal){seed_events,512,2};
    seed_events[0]=(IvnEvent){IVN_IO_READ,0,BASE-8,0x04000180,0,998};
    seed_events[1]=(IvnEvent){IVN_IO_READ,1,BASE-4,0x04000180,0,999};
#ifdef AUTHORED_RECORD_CLEAR
    if(record_mode==4 || !strcmp(record_fault,"lifetime-short")) {
        seed_history.count=record_mode==4?497:498;
        for(size_t i=2;i<seed_history.count;++i)seed_events[i]=seed_events[1];
    }
#endif
    size_t initial_history=seed_history.count;
    /* Produce starting frames/PC/permissions/history through actual native BLs. */
    for(unsigned c=0;c<2;++c) {
        ok(ivn_arm_step(&bridge_seed,c));++seed.turns;ok(ivn_advance(&seed,seed.now+1));
        ok(ivn_journal_drain(&seed_history,&seed));
    }
    check(seed.now==1002 && seed.turns==702 && seed.cpu[0].depth==3 && seed.cpu[1].depth==3 && seed_history.count==initial_history+2);
}
/* Scheduling bookkeeping over fixed authored sequences, not an instruction
 * evaluator. Literal request-offset table independently checks this ordering. */
static void expected(IvnStateCopy* out,const IvnStateCopy* start,unsigned first,unsigned q,unsigned fixture,unsigned final) {
    ok(ivn_state_copy(out,&start->world,&start->journal));IvnWorld* w=&out->world;
    unsigned count[2]={0,0},next=first,remaining=0,request=0,tail=0,total=final?149:141;
    for(unsigned i=0;i<total;++i) {
        unsigned c=0;
        if(i>=45) {if(next==1 && count[1]==21){next=0;remaining=0;}c=next;}
        ++count[c];
        if(c && count[1]==20)tail=i;
        if(c && count[1]==21)request=i;
        if(i>=45) {if(!remaining)remaining=q;if(!--remaining)next=c^1;}
    }
    if(next==1 && count[1]==21){next=0;remaining=0;} /* Stop/checkpoint dispatch selection. */
    static const unsigned offsets[2][3]={{86,87,89},{85,85,85}};
    check(request==offsets[first][q==1?0:q==2?1:2]);check(count[0]==(final?128u:120u) && count[1]==21);
    w->now+=total;w->turns+=total;w->next_cpu=next;w->remaining=remaining;w->quantum[0]=w->quantum[1]=q;
    for(unsigned c=0;c<2;++c){w->cpu[c].steps+=count[c];w->cpu[c].memory_ops+=2;}
    w->cpu[0].r[15]=final?STOP:CHECKPOINT;
    w->cpu[1].r[5]=w->cpu[0].r[4];w->cpu[1].known|=1u<<5;w->cpu[1].r[15]=BASE+160;
    w->cpu[1].cpsr|=32;w->cpu[1].blocked=1;w->cpu[1].deadline=start->world.now+request+1024;
    w->cpu[1].continuation=BASE+162;w->cpu[1].delay_used+=1024;
    w->port_pending.active=1;w->port_pending.depth=3;w->port_pending.sp=w->cpu[1].r[13];
    w->port_pending.lr=w->cpu[1].r[14];w->port_pending.control=w->cpu[1].cpsr&255;
    memcpy(w->port_pending.frames,w->cpu[1].frames,3*sizeof(IvnFrame));
    unsigned locations[3]={1024,w->cpu[0].r[13]-BASE-4,w->cpu[1].r[13]-BASE-4};
    for(unsigned k=0;k<3;++k) {put32(out->regions[0].bytes+locations[k],w->cpu[0].r[4]);memset(out->regions[0].state+locations[k],IVN_KNOWN,4);}
    memset(out->regions[0].permissions+256,IVN_R|IVN_X,final?512:480);
    memset(out->regions[0].permissions+64,IVN_R|IVN_X,80);memset(out->regions[0].permissions+160,IVN_R|IVN_X,4);
    IvnEvent* e=out->journal.events;size_t n=out->journal.count;
    e[n++]=(IvnEvent){IVN_TAIL,1,BASE+140,(BASE+160)|1,0,start->world.now+tail};
    e[n++]=(IvnEvent){IVN_DELAY_BEGIN,1,BASE+160,1024,1,start->world.now+request};
    if(final) {
        uint32_t a=views[fixture][0];w->exmem=(IvaliceExmemState){1,{a&0x7f,views[fixture][1]&0x7f},(a&~0x7fu)|0x880,1};
        w->cpu[0].r[1]=a|0x880;w->cpu[0].r[6]=42;w->cpu[0].r[7]=9;w->cpu[0].known|=(1u<<1)|(1u<<6)|(1u<<7);
        w->cpu[0].memory_ops+=4;
        const unsigned offset[4]={0,4,5,7},value[4]={a,a|0x800,a|0x800,a|0x880};
        for(unsigned i=0;i<4;++i)e[n++]=(IvnEvent){i==0 || i==2?IVN_IO_READ:IVN_IO_WRITE,0,
            CHECKPOINT+4*offset[i],IVALICE_EXMEM_ADDRESS,value[i],start->world.now+141+offset[i]};
    }
    out->journal.count=n;
    check(w->now==(final?1151u:1143u) && w->turns==(final?851u:843u));
    check(w->cpu[0].steps==(final?139u:131u) && w->cpu[1].steps==42);
    check(w->cpu[0].memory_ops==(final?13u:9u) && w->cpu[1].memory_ops==11);
    ok(ivn_journal_reserve(&out->journal,w,0));
}
typedef struct StepArg {IvnArmBridge* bridge;unsigned fault,retired;} StepArg;
static IvnResult step(IvnWorld* w,unsigned c,void* arg) {
    StepArg* s=arg;check(w==s->bridge->world);
    if(s->fault==1 && !s->retired)return IVN_DONE;
    if(s->fault==2 && !s->retired)return IVN_OK;
    IvaliceNativeCpuContext peer=w->cpu[c^1];uint64_t pc=s->bridge->compiled_instructions[c^1],cycles=s->bridge->cycles[c^1];
    IvnResult z=ivn_arm_step(s->bridge,c);if(z!=IVN_OK)return z;
    check(!memcmp(&peer,w->cpu+(c^1),sizeof(peer)) && pc==s->bridge->compiled_instructions[c^1] && cycles==s->bridge->cycles[c^1]);
    ++s->retired;
    if(s->fault==3 && s->retired==1)w->cpu[0].blocked=1;
    if(s->fault==4 && s->retired==1)++w->cpu[c^1].steps;
    if(s->fault==5 && s->retired==142)w->cpu[1].deadline=w->now+1;
    if(s->fault==6 && s->retired==149)w->cpu[0].r[15]+=4;
    if(s->fault==7 && s->retired==149)w->events[w->event_count-1].time-=1;
    if(s->fault==8 && c==0 && w->cpu[0].r[15]==STOP)return IVN_DONE;
    if(s->fault==9 && c==0 && w->cpu[0].r[15]==STOP)--w->cpu[0].steps;
    return IVN_OK;
}
static IvnResult run(IvnStateCopy* actual,IvnExmemStageCase* p,unsigned fault,IvnArmBridge* b) {
    *b=bridge_seed;b->world=&actual->world;StepArg arg={b,fault,0};const IvnNativeStep steps[2]={step,step};
    return ivn_run_exmem_stage(&actual->world,steps,&arg,&actual->journal,p);
}
static IvnExmemStageCase plan(unsigned input,unsigned first,unsigned q,unsigned f,IvnStateCopy* before,IvnStateCopy* after) {
    IvnExmemStageCase p={0};p.version=1;p.case_index=input;p.first=first;p.quantum=q;p.fixture=f;
    p.checkpoint_pc=CHECKPOINT;p.stop_pc=STOP;memcpy(p.words,words,sizeof(words));
    p.parameters=(IvaliceExmemParameters){1,{views[f][0],views[f][1]},1};
    p.before=&before->world;p.before_history=&before->journal;p.after=&after->world;p.after_history=&after->journal;return p;
}
static void hash_check(const IvnArmBridge* b) {
    for(unsigned c=0;c<2;++c) {
        uint32_t h=bridge_seed.path_hash[c];unsigned n=c?21:128;
        for(unsigned i=0;i<n;++i) {unsigned pc=c?(i==20?160:64+4*i):256+4*i;h=(h^(BASE+pc))*16777619u;}
        check(b->path_hash[c]==h && b->compiled_instructions[c]==bridge_seed.compiled_instructions[c]+n && b->cycles[c]>bridge_seed.cycles[c]);
    }
}
static void mismatch_controls(const IvnStateCopy* start,IvnStateCopy* before,IvnStateCopy* after) {
    /* One independent old-checkpoint field is wrong per run. All are observed
     * before EXMEM init, including preserved raw unavailable fields. */
    for(unsigned m=0;m<32;++m) {
        IvnStateCopy actual={0},bad={0};IvnArmBridge b;
        ok(ivn_state_copy(&actual,&start->world,&start->journal));ok(ivn_state_copy(&bad,&before->world,&before->journal));
        IvnExmemStageCase p=plan(0,0,1,0,&bad,after);IvnWorld* w=&bad.world;
        switch(m) {
        case 0:w->cpu[0].known^=1u<<11;break;case 1:w->cpu[0].r[11]^=1;break;
        case 2:w->cpu[0].flags_known^=IVN_C;break;case 3:w->cpu[0].cpsr^=IVN_C;break;
        case 4:w->cpu[0].frames[2].tag+=4;break;case 5:w->cpu[0].frames[7].sp^=1;break;
        case 6:w->cpu[0].banks[2].spsr^=1;break;case 7:w->cpu[0].r[13]-=4;break;
        case 8:w->port_pending.frames[1].tag+=4;break;case 9:w->port_pending.control^=0x80;break;
        case 10:++w->cpu[1].deadline;break;case 11:++w->cpu[1].continuation;break;
        case 12:++w->cpu[0].steps;break;case 13:++w->cpu[1].memory_ops;break;
        case 14:++w->cpu[1].delay_limit;break;case 15:++w->time_limit;break;
        case 16:++w->turn_limit;break;case 17:++w->turns;break;
        case 18:++w->now;break;case 19:w->ipc.queue[0][0]^=1;break;
        case 20:w->ipc.interrupt_flags[1]^=1;break;case 21:w->ipc.events+=1;break;
        case 22:bad.regions[0].bytes[1024]^=1;break;case 23:bad.regions[0].state[1024]=IVN_OPAQUE;break;
        case 24:bad.regions[0].permissions[256]=IVN_R|IVN_W;break;
        case 25:bad.regions[0].bytes[1900]^=1;break;case 26:bad.maps[3].permissions=IVN_R;break;
        case 27:bad.targets[1].pc+=4;break;case 28:bad.events[0].b^=1;break;
        case 29:bad.events[5].time-=1;break;case 30:w->event_limit=7;break;
        case 31:w->cpu[0].step_limit+=1;break;
        }
        check(run(&actual,&p,0,&b)!=IVN_DONE);check(!actual.world.exmem.profile);ok(ivn_state_guards(&actual));
        ivn_state_release(&actual);ivn_state_release(&bad);++controls;
    }
    for(unsigned fault=1;fault<=9;++fault) {
        IvnStateCopy a={0};IvnArmBridge b;ok(ivn_state_copy(&a,&start->world,&start->journal));
        IvnExmemStageCase p=plan(0,0,1,0,before,after);check(run(&a,&p,fault,&b)!=IVN_DONE);ok(ivn_state_guards(&a));ivn_state_release(&a);++controls;
    }
    for(unsigned m=0;m<19;++m) {
        IvnStateCopy a={0};IvnArmBridge b;ok(ivn_state_copy(&a,&start->world,&start->journal));
        IvnExmemStageCase p=plan(0,0,1,0,before,after);
        switch(m) {
        case 0:p.version=0;break;case 1:p.parameters.cartridge_idle=0;break;case 2:p.parameters.view[1]^=0x80;break;
        case 3:p.fixture=4;break;case 4:p.words[7]^=1;break;case 5:p.stop_pc+=4;break;
        case 6:a.world.cpu[0].step_limit=a.world.cpu[0].steps+44;break;
        case 7:a.world.time_limit=a.world.now+44;break;case 8:a.world.turn_limit=a.world.turns+44;break;
        case 9:a.journal.capacity=9;break;case 10:a.world.cpu[0].blocked=1;break;
        case 11:p.before=&a.world;p.before_history=&a.journal;break;
        case 12:a.world.exmem=(IvaliceExmemState){1,{0,0},0,1};break;
        case 13:p.parameters.profile=0;break;case 14:a.world.port_pending.active=1;break;
        case 15:a.regions[0].state=a.regions[0].bytes;break;
        case 16:a.world.maps=before->world.maps;break;
        case 17:a.journal.events=before->journal.events;break;
        case 18:a.regions[0].bytes=before->regions[0].bytes;break;
        }
        check(run(&a,&p,0,&b)!=IVN_DONE);
        /* Restore deliberate pointer sabotage before inspecting owned guards. */
        a.regions[0].state=a.allocations[1]+16;a.regions[0].bytes=a.allocations[0]+16;
        a.world.maps=a.maps;a.journal.events=a.events;
        ok(ivn_state_guards(&a));ivn_state_release(&a);++controls;
    }
    for(unsigned m=0;m<4;++m) {
        IvnStateCopy a={0},bad={0};IvnArmBridge b;ok(ivn_state_copy(&a,&start->world,&start->journal));
        ok(ivn_state_copy(&bad,&after->world,&after->journal));
        IvnExmemStageCase p=plan(0,0,1,0,before,&bad);
        if(m==0)bad.world.cpu[0].r[1]^=1;
        if(m==1)bad.regions[0].permissions[768]=IVN_R|IVN_X;
        if(m==2)--bad.journal.count;
        if(m==3)bad.events[9].b^=1;
        check(run(&a,&p,0,&b)!=IVN_DONE);ok(ivn_state_guards(&a));ivn_state_release(&a);ivn_state_release(&bad);++controls;
    }
    /* These controls reach the inline checkpoint with matching old state, so
     * they exercise actual reserve/native preflight rather than a bad oracle. */
    for(unsigned m=0;m<3;++m) {
        IvnStateCopy a={0},pre={0},post={0};IvnArmBridge b;
        ok(ivn_state_copy(&a,&start->world,&start->journal));ok(ivn_state_copy(&pre,&before->world,&before->journal));
        ok(ivn_state_copy(&post,&after->world,&after->journal));
        IvnExmemStageCase p=plan(0,0,1,0,&pre,&post);
        if(m==0) {a.journal.capacity=pre.journal.capacity=9;post.journal.capacity=10;}
        if(m==1) {a.world.cpu[0].known&=~4u;pre.world.cpu[0].known&=~4u;post.world.cpu[0].known&=~4u;}
        if(m==2) {a.world.cpu[0].memory_limit=pre.world.cpu[0].memory_limit=9;post.world.cpu[0].memory_limit=13;}
        IvnResult z=run(&a,&p,0,&b);
        check(z==(m==1?IVN_UNKNOWN_VALUE:IVN_LIMIT));
        check(a.world.cpu[0].r[15]==CHECKPOINT && a.world.now==1143 && a.journal.count==6);
        check(a.world.exmem.profile==(m==1?1u:0u));
        ok(ivn_state_guards(&a));ivn_state_release(&a);ivn_state_release(&pre);ivn_state_release(&post);++controls;
    }
    /* Actual accepted old endpoint is pending. Both the old segment and the
     * extension reject it as a new entry, without completing or reseeding it. */
    {
        IvnStateCopy a={0},unchanged={0};IvnArmBridge b=bridge_seed;
        ok(ivn_state_copy(&a,&before->world,&before->journal));ok(ivn_state_copy(&unchanged,&a.world,&a.journal));
        IvnExmemStageCase p=plan(0,0,1,0,before,after);
        check(run(&a,&p,0,&b)==IVN_INVALID);ok(ivn_state_equal(&a.world,&a.journal,&unchanged.world,&unchanged.journal));++controls;
        b.world=&a.world;StepArg arg={&b,0,0};const IvnNativeStep callbacks[2]={step,step};
        IvnNativeSegment old={0,45,0,1,0,CHECKPOINT};
        check(ivn_run_segment(&a.world,callbacks,&arg,&old)==IVN_INVALID);
        ok(ivn_state_equal(&a.world,&a.journal,&unchanged.world,&unchanged.journal));++controls;
        ivn_state_release(&a);ivn_state_release(&unchanged);
    }
}
/* Review regressions use independent literal endpoint counts. Limits are set
 * consistently in actual/before/after views, never renewed during execution. */
static void connected_budget(unsigned mask,unsigned short_kind,unsigned trace) {
    setup(17);IvnStateCopy start={0},a={0},pre={0},post={0};IvnArmBridge b;
    ok(ivn_state_copy(&start,&seed,&seed_history));ok(ivn_state_copy(&a,&start.world,&start.journal));
    expected(&pre,&start,0,1,0,0);expected(&post,&start,0,1,0,1);
    IvnStateCopy* all[3]={&a,&pre,&post};
    for(unsigned i=0;i<3;++i) {
        if(mask&1)all[i]->world.cpu[0].step_limit=139-(short_kind==1?1u:0u);
        if(mask&2)all[i]->world.turn_limit=851-(short_kind==1?1u:0u);
        all[i]->world.cpu[0].memory_limit=short_kind==2?12:13;
        all[i]->journal.capacity=short_kind==3?9:10;
    }
    IvnExmemStageCase p=plan(0,0,1,0,&pre,&post);
    if(short_kind){p.after=&pre.world;p.after_history=&pre.journal;}
    IvnResult z=run(&a,&p,0,&b);
    if(trace)printf("EXMEM_BUDGET_OBSERVED mask=%u result=%s cpu0=%llu turns=%llu time=%llu at_stop=%u\n",
        mask,ivn_result_name(z),(unsigned long long)a.world.cpu[0].steps,
        (unsigned long long)a.world.turns,(unsigned long long)a.world.now,a.world.cpu[0].r[15]==STOP);
    if(short_kind) {
        check(z==IVN_LIMIT);ok(ivn_state_equal(&a.world,&a.journal,&pre.world,&pre.journal));
        check(!a.world.exmem.profile && b.compiled_instructions[0]==bridge_seed.compiled_instructions[0]+120 &&
              b.compiled_instructions[1]==bridge_seed.compiled_instructions[1]+21);++controls;
    } else {
        check(z==IVN_DONE);ok(ivn_state_equal(&a.world,&a.journal,&post.world,&post.journal));hash_check(&b);
        check(a.world.cpu[0].memory_ops==a.world.cpu[0].memory_limit && a.journal.count==a.journal.capacity);
        check(a.world.cpu[1].blocked && a.world.port_pending.active && a.world.cpu[1].deadline>a.world.now);
    }
    check(a.regions[0].permissions[768]==(IVN_R|IVN_W));ok(ivn_state_guards(&a));
    ivn_state_release(&start);ivn_state_release(&a);ivn_state_release(&pre);ivn_state_release(&post);
}
static void prefix_budget(unsigned mask,unsigned one_short,unsigned trace,unsigned fault) {
    setup(17);IvnStateCopy a={0},e={0};IvnArmBridge b=bridge_seed;
    ok(ivn_state_copy(&a,&seed,&seed_history));
    /* Explicit authored-only entry, not a resumed game checkpoint or service
     * response. The connected pending fixture cannot have an exact time cap. */
    a.world.cpu[0].r[15]=CHECKPOINT;a.world.cpu[0].memory_limit=11;a.journal.capacity=8;
    if(mask&1)a.world.cpu[0].step_limit=19-(one_short?1u:0u);
    if(mask&2)a.world.turn_limit=710-(one_short?1u:0u);
    if(mask&4)a.world.time_limit=1010-(one_short?1u:0u);
    IvaliceExmemParameters parameters={1,{0,0x7f},1};
    check(ivalice_exmem_init(&a.world.exmem,&parameters)==IVALICE_EXMEM_OK);
    ok(ivn_journal_reserve(&a.journal,&a.world,4));ok(ivn_state_copy(&e,&a.world,&a.journal));
    unsigned retired=one_short?7:8;IvnWorld* w=&e.world;
    w->cpu[0].steps+=retired;w->cpu[0].memory_ops+=one_short?3:4;w->now+=retired;w->turns+=retired;
    w->cpu[0].r[1]=0x880;w->cpu[0].r[6]=42;w->cpu[0].r[7]=9;w->cpu[0].r[15]=CHECKPOINT+retired*4;
    w->cpu[0].known|=(1u<<1)|(1u<<6)|(1u<<7);w->quantum[0]=w->quantum[1]=8;
    w->next_cpu=one_short?0:1;w->remaining=one_short?1:0;
    w->exmem=(IvaliceExmemState){1,{0,0x7f},one_short?0x800:0x880,1};
    memset(e.regions[0].permissions+736,IVN_R|IVN_X,retired*4);
    const unsigned offsets[4]={0,4,5,7},values[4]={0,0x800,0x800,0x880};
    for(unsigned i=0;i<(one_short?3u:4u);++i)e.events[e.journal.count++]=(IvnEvent){i==0 || i==2?IVN_IO_READ:IVN_IO_WRITE,
        0,CHECKPOINT+4*offsets[i],IVALICE_EXMEM_ADDRESS,values[i],1002+offsets[i]};
    b.world=&a.world;StepArg arg={&b,fault,0};const IvnNativeStep callbacks[2]={step,step};
    IvnNativeSegment segment={0,0,0,8,0,STOP};
    IvnResult z=ivn_run_segment_to_stop(&a.world,callbacks,&arg,&segment);
    if(trace)printf("EXMEM_PREFIX_BUDGET_OBSERVED mask=%u result=%s cpu0=%llu turns=%llu time=%llu at_stop=%u\n",
        mask,ivn_result_name(z),(unsigned long long)a.world.cpu[0].steps,
        (unsigned long long)a.world.turns,(unsigned long long)a.world.now,a.world.cpu[0].r[15]==STOP);
    if(fault) {
        check(z==IVN_INVALID);w->now=1009;w->turns=709;w->next_cpu=0;w->remaining=1;
        if(fault==9)--w->cpu[0].steps;
    } else check(z==(one_short?IVN_LIMIT:IVN_DONE));
    ok(ivn_journal_drain(&a.journal,&a.world));
    ok(ivn_state_equal(&a.world,&a.journal,&e.world,&e.journal));
    check(arg.retired==retired && b.compiled_instructions[0]==bridge_seed.compiled_instructions[0]+retired &&
          b.compiled_instructions[1]==bridge_seed.compiled_instructions[1] && b.path_hash[1]==bridge_seed.path_hash[1] &&
          b.cycles[1]==bridge_seed.cycles[1] && !a.world.port_pending.active);
    check(a.regions[0].permissions[768]==(IVN_R|IVN_W));ok(ivn_state_guards(&a));
    if(one_short || fault)++controls;
    ivn_state_release(&a);ivn_state_release(&e);
}
static void budget_checks(void) {
    for(unsigned mask=0;mask<4;++mask)connected_budget(mask,0,0);
    for(unsigned mask=1;mask<4;++mask)connected_budget(mask,1,0);
    connected_budget(0,2,0);connected_budget(0,3,0);
    for(unsigned mask=0;mask<8;++mask)prefix_budget(mask,0,0,0);
    for(unsigned mask=1;mask<8;++mask)prefix_budget(mask,1,0,0);
    prefix_budget(0,0,0,8);prefix_budget(0,0,0,9);
    puts("EXMEM_STAGE_BUDGET_PASS connected=4 prefix=8 rejections=14");
}
static IvnDelayCpu delay_cpu_view(const IvaliceNativeCpuContext* p,const IvaliceNativeCpuContext* origin,unsigned reset) {
    IvnDelayCpu e={0};memcpy(e.r,p->r,sizeof(e.r));e.known=p->known;e.cpsr=p->cpsr;e.flags_known=p->flags_known;
    e.depth=p->depth;memcpy(e.frames,p->frames,sizeof(e.frames));
    if(!reset){e.steps=p->steps-origin->steps;e.memory_ops=p->memory_ops-origin->memory_ops;}return e;
}
#ifdef AUTHORED_RECORD_CLEAR
#ifdef AUTHORED_CLEAR_MATERIALIZER
#include "authored_clear_materializer.inc"
#else
#include "authored_record_clear.inc"
#endif
#endif
static void handoff_checks(unsigned negative) {
#ifdef AUTHORED_SERIALIZED_EXMEM
    extern const IvnExmemObservation ivn_exmem_observations[];
    extern const unsigned ivn_exmem_observation_count;
    check(ivn_exmem_observation_count==48);
#endif
    const unsigned qs[3]={1,2,4};unsigned ran=0;
    for(unsigned input=0;input<2;++input)for(unsigned first=0;first<2;++first)for(unsigned qi=0;qi<3;++qi) {
        setup(input?29:17);IvnStateCopy start={0},pre={0},post[4]={{0}};
        ok(ivn_state_copy(&start,&seed,&seed_history));expected(&pre,&start,first,qs[qi],0,0);
        IvnPostSyncCase old={0};old.start_time=1002;old.start_turns=702;old.start_history=start.journal.count;old.start_delay=7;
        old.start_steps[0]=11;old.start_steps[1]=21;old.start_memory[0]=7;old.start_memory[1]=9;
        old.max_ticks=1024;old.stop_pc=CHECKPOINT;old.shared_physical=0x1400;old.shared_width=4;
        old.shared_value=input?29:17;old.consumer_pc=BASE+64;old.consumer_reg=5;
        old.pending=pre.world.port_pending;old.deadline=pre.world.cpu[1].deadline;old.entered_at=old.deadline-1024;
        old.run.case_index=input;old.run.first=first;old.run.quantum=qs[qi];old.run.time=141;old.run.ipc=start.world.ipc;
        for(unsigned c=0;c<2;++c) {
            old.start[c]=delay_cpu_view(start.world.cpu+c,start.world.cpu+c,1);
            old.run.cpu[c]=delay_cpu_view(pre.world.cpu+c,start.world.cpu+c,0);old.producer[c]=old.start[c];
        }
        old.producer[0].r[15]=BASE+256+45*4;old.producer[0].steps=45;old.producer[0].memory_ops=2;
        IvnDelayPatch patches[3]={{1024,4,old.shared_value,IVN_KNOWN},
            {start.world.cpu[0].r[13]-BASE-4,4,old.shared_value,IVN_KNOWN},
            {start.world.cpu[1].r[13]-BASE-4,4,old.shared_value,IVN_KNOWN}};
        old.run.patches=patches;old.run.patch_count=3;old.producer_patches=patches;old.producer_patch_count=2;
        IvnDelayRetirement retired[141],seals[142];unsigned done[2]={0,0},next=first,remaining=0;
        for(unsigned i=0;i<141;++i) {
            unsigned c=0;if(i>=45){if(next==1 && done[1]==21){next=0;remaining=0;}c=next;}
            unsigned pc=c?(done[1]==20?160:64+4*done[1]):256+4*done[0];
            retired[i]=seals[i]=(IvnDelayRetirement){c,BASE+pc};++done[c];
            if(i>=45){if(!remaining)remaining=qs[qi];if(!--remaining)next=c^1u;}
        }
        seals[141]=(IvnDelayRetirement){1,BASE+162};old.run.retired=retired;old.run.retired_count=141;
        old.seals=seals;old.seal_count=142;old.producer_seals=retired;old.producer_seal_count=45;
        IvnEvent events[2]={pre.events[start.journal.count],pre.events[start.journal.count+1]};for(unsigned j=0;j<2;++j)events[j].time-=1002;
        old.run.events=events;old.run.event_count=2;
        IvnExmemObservation observations[4]={{0}};
        for(unsigned f=0;f<4;++f) {
            expected(post+f,&start,first,qs[qi],f,1);IvnExmemObservation* e=observations+f;
            e->case_index=input;e->first=first;e->quantum=qs[qi];e->fixture=f;e->checkpoint_pc=CHECKPOINT;e->stop_pc=STOP;
            memcpy(e->words,words,sizeof(words));e->parameters=(IvaliceExmemParameters){1,{views[f][0],views[f][1]},1};
            e->cpu0_after=delay_cpu_view(post[f].world.cpu,start.world.cpu,0);
            e->before_time=1143;e->before_turns=843;e->after_time=1151;e->after_turns=851;
            for(unsigned c=0;c<2;++c){e->before_steps[c]=pre.world.cpu[c].steps;e->before_memory[c]=pre.world.cpu[c].memory_ops;
                e->after_steps[c]=post[f].world.cpu[c].steps;e->after_memory[c]=post[f].world.cpu[c].memory_ops;}
            e->history_before=pre.journal.count;e->history_after=post[f].journal.count;e->deadline=pre.world.cpu[1].deadline;
            e->before_next=pre.world.next_cpu;e->before_remaining=pre.world.remaining;
            e->after_next=post[f].world.next_cpu;e->after_remaining=post[f].world.remaining;
            memcpy(e->io,post[f].events+pre.journal.count,sizeof(e->io));
        }
#ifdef AUTHORED_SERIALIZED_EXMEM
        for(unsigned f=0;f<4;++f) {
            unsigned matched=0;
            for(unsigned i=0;i<ivn_exmem_observation_count;++i) {
                const IvnExmemObservation* e=ivn_exmem_observations+i;
                if(e->case_index==input && e->first==first && e->quantum==qs[qi] && e->fixture==f){observations[f]=*e;++matched;}
            }
            check(matched==1);
        }
#endif
        seed.cpu[0].halted=seed.cpu[1].halted=1;
        if(negative) {
            /* Every rejection gets its own actual parked parent, never an
             * expected-state execution seed. Rebinding expectations cannot
             * authorize a changed known result or retirement. */
            for(unsigned control=0;control<12;++control) {
                IvnStateCopy a={0};ok(ivn_state_copy(&a,&seed,&seed_history));
                IvnArmBridge b=bridge_seed;b.world=&a.world;
                IvnPostSyncCase bad=old;IvnExmemObservation obs[4];memcpy(obs,observations,sizeof(obs));
                IvnDelayRetirement wrong[141];memcpy(wrong,retired,sizeof(wrong));
                unsigned count=4;
                switch(control) {
                case 0:count=3;break;
                case 1:obs[1].fixture=obs[0].fixture;break;
                case 2:obs[0].stop_pc+=4;break;
                case 3:obs[0].cpu0_after.r[6]^=1;break;
                case 4:obs[0].io[0].b^=1;break;
                case 5:bad.start[0].r[15]+=4;break;
                case 6:bad.producer[0].r[15]+=4;break;
                case 7:wrong[50].pc+=4;bad.run.retired=wrong;break;
                case 8:bad.pending.lr^=4;break;
                case 9:obs[0].history_after+=1;break;
                case 10:obs[0].after_memory[0]+=1;break;
                case 11:a.world.port_pending.active=1;break;
                }
                check(ivn_exmem_extend_actual(&a.world,&b,&a.journal,&bad,obs,count,0)!=IVN_OK);
                check(a.world.cpu[0].steps==seed.cpu[0].steps && a.world.cpu[1].steps==seed.cpu[1].steps &&
                    a.world.now==seed.now && a.world.turns==seed.turns && !a.world.exmem.profile && a.journal.count==seed_history.count);
                check(!memcmp(a.regions[0].bytes,bytes,SIZE) && !memcmp(a.regions[0].state,state,SIZE) && !memcmp(a.regions[0].permissions,perms,SIZE));
                ok(ivn_state_guards(&a));ivn_state_release(&a);
            }
            for(unsigned f=0;f<4;++f)ivn_state_release(post+f);
            ivn_state_release(&pre);ivn_state_release(&start);
            puts("AUTHORED_EXMEM_HANDOFF_CONTROLS_PASS controls=12 actual_parent_preserved=1");return;
        }
#ifdef AUTHORED_RECORD_CLEAR
        if(record_mode)ok(ivn_exmem_extend_with_continuation(&seed,&bridge_seed,&seed_history,&old,observations,4,0,record_continue,NULL));
        else
#endif
        ok(ivn_exmem_extend_actual(&seed,&bridge_seed,&seed_history,&old,observations,4,0));
        ran+=4;
        ok(ivn_state_equal(&seed,&seed_history,&start.world,&start.journal));
        for(unsigned f=0;f<4;++f)ivn_state_release(post+f);
        ivn_state_release(&pre);ivn_state_release(&start);
    }
    printf("AUTHORED_EXMEM_HANDOFF_PASS cases=%u root_unchanged=1 unknown_not_inputs=1\n",ran);
}
int main(int argc,char** argv) {
#ifdef AUTHORED_RECORD_CLEAR
    if(argc==3 && !strcmp(argv[1],"--record-clear-control")) {
        record_mode=3;record_fault=argv[2];handoff_checks(0);return 2;
    }
    if(argc==2 && (!strcmp(argv[1],"--record-clear") || !strcmp(argv[1],"--record-clear-mismatch") ||
                  !strcmp(argv[1],"--record-clear-exact") || !strcmp(argv[1],"--record-clear-lifetime"))) {
        record_mode=!strcmp(argv[1],"--record-clear-mismatch")?2:!strcmp(argv[1],"--record-clear-lifetime")?4:
                    !strcmp(argv[1],"--record-clear-exact")?5:1;
        handoff_checks(0);check(record_seen==48);
        printf("AUTHORED_RECORD_CLEAR_PASS cases=48 mode=%u original_execution=0\n",record_mode);return 0;
    }
#endif
    if(argc==2) {
        if(!strcmp(argv[1],"--handoff")){handoff_checks(0);return 0;}
        if(!strcmp(argv[1],"--handoff-controls")){handoff_checks(1);return 0;}
        if(!strcmp(argv[1],"--exact-step")){connected_budget(1,0,1);return 0;}
        if(!strcmp(argv[1],"--exact-turn")){connected_budget(2,0,1);return 0;}
        if(!strcmp(argv[1],"--exact-time")){prefix_budget(4,0,1,0);return 0;}
        return 2;
    }
    IvnExmemStageCase matrix[48];unsigned n=0;const unsigned qs[3]={1,2,4};
    for(unsigned input=0;input<2;++input) {
        setup(input?29:17);IvnStateCopy start={0};ok(ivn_state_copy(&start,&seed,&seed_history));
        for(unsigned first=0;first<2;++first)for(unsigned qi=0;qi<3;++qi)for(unsigned f=0;f<4;++f) {
            IvnStateCopy actual={0},before={0},after={0},untouched={0};IvnArmBridge b;
            ok(ivn_state_copy(&actual,&start.world,&start.journal));ok(ivn_state_copy(&untouched,&start.world,&start.journal));
            expected(&before,&start,first,qs[qi],f,0);expected(&after,&start,first,qs[qi],f,1);
            IvnExmemStageCase p=plan(input,first,qs[qi],f,&before,&after);matrix[n++]=p;
            /* Matrix stores only scalar keys; clear dead expected pointers. */
            matrix[n-1].before=matrix[n-1].after=NULL;matrix[n-1].before_history=matrix[n-1].after_history=NULL;
            check(run(&actual,&p,0,&b)==IVN_DONE);hash_check(&b);
            ok(ivn_state_equal(&untouched.world,&untouched.journal,&start.world,&start.journal));
            ok(ivn_state_equal(&seed,&seed_history,&start.world,&start.journal));
            check(actual.regions[0].bytes!=start.regions[0].bytes && actual.regions[0].state!=start.regions[0].state &&
                  actual.regions[0].permissions!=start.regions[0].permissions && actual.events!=start.events);
            ok(ivn_state_guards(&actual));ok(ivn_state_guards(&before));ok(ivn_state_guards(&after));ok(ivn_state_guards(&untouched));
            check(actual.regions[0].permissions[768]==(IVN_R|IVN_W));
            printf("EXMEM_STAGE_CASE case=%u first=%u quantum=%u fixture=%u retired=149 cpu0=128 cpu1=21 io=4 pending=1\n",input,first,qs[qi],f);
            if(!input && !first && !qi && !f)mismatch_controls(&start,&before,&after);
            ivn_state_release(&actual);ivn_state_release(&before);ivn_state_release(&after);ivn_state_release(&untouched);
        }
        /* Owned backing, journal and metadata guards reject observer corruption. */
        start.allocations[0][0]^=1;check(ivn_state_guards(&start)==IVN_MEMORY);start.allocations[0][0]^=1;++controls;
        ++start.regions[0].size;check(ivn_state_guards(&start)==IVN_INVALID);--start.regions[0].size;++controls;
        IvnStateCopy occupied={0};ok(ivn_state_copy(&occupied,&start.world,&start.journal));
        check(ivn_state_copy(&occupied,&start.world,&start.journal)==IVN_INVALID);++controls;
        check(ivn_state_copy((IvnStateCopy*)start.regions[0].bytes,&start.world,&start.journal)==IVN_INVALID);++controls;
        uint8_t* prior=start.regions[0].state;start.regions[0].state=start.regions[0].bytes;
        IvnStateCopy refused={0};check(ivn_state_copy(&refused,&start.world,&start.journal)==IVN_INVALID);start.regions[0].state=prior;++controls;
        ivn_state_release(&occupied);ivn_state_release(&start);
    }
    ok(ivn_exmem_stage_matrix(matrix,n));
    check(ivn_exmem_stage_matrix(matrix,n-1)==IVN_INVALID);++controls;
    matrix[47]=matrix[0];check(ivn_exmem_stage_matrix(matrix,48)==IVN_INVALID);++controls;
    budget_checks();
    printf("EXMEM_STAGE_PASS cases=%u controls=%u assertions=%u original_execution=0\n",n,controls,assertions);return 0;
}
