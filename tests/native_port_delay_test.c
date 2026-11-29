/* Expectations: PORT_DELAY_PROTOCOL_CASES.md, written before the adapter.
 * No instruction semantics are implemented here: each step invokes compiled C. */
#include "ivalice_native_arm_bridge.h"
#include "ivalice_native_schedule.h"
#include "ivalice_native_segment.h"
#include "ivalice_native_journal.h"
#include "runtime_arm.h"
#include "port_identity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BASE 0x02010000u
#define ALIAS 0x03010000u
#define SIZE 2048u
static IvnWorld w;static IvnArmBridge b;
static uint8_t bytes[SIZE],state[SIZE],perms[SIZE],initial[SIZE];
static uint8_t executed[SIZE];
static IvnRegion region;static IvnMap maps[4];static IvnTarget targets[128];
static IvnArmSite sites[2][64];static IvnArmEdge edges[128];static unsigned nedge;
static IvaliceIpcState initial_ipc;static uint32_t initial_regs[2][16];
static IvnBank initial_banks[2][3];
static unsigned observed[3],returned[3],stores[3],acks[3],retired;
static IvnEvent journal_events[1024];static IvnEventJournal journal;
static unsigned use_journal,wrapper_only;
static const struct {uint32_t offset,word,reads,writes,flags,kind,registers,owner,thumb;} rec[]={
#include "port_metadata.inc"
};
extern const NdsDispatchEntry g_dispatch_authored_cpu0[],g_dispatch_authored_cpu1[];
extern const unsigned g_dispatch_authored_cpu0_len,g_dispatch_authored_cpu1_len;
unsigned port0_static(void);unsigned port1_static(void);
const char *port0_bank_sha256(void),*port1_bank_sha256(void),*port0_site_sha256(void),*port1_site_sha256(void);
static void check_line(int yes,unsigned line) {if(!yes){fprintf(stderr,"PORT_DELAY_MISMATCH line=%u\n",line);exit(2);}}
#define check(x) check_line(!!(x),__LINE__)
static void ok(IvnResult z) {if(z!=IVN_OK){fprintf(stderr,"result=%s\n",ivn_result_name(z));exit(2);}}
static void reject(const char* why) {fprintf(stderr,"PORT_DELAY_REJECT: %s\n",why);exit(86);}
static void edge(unsigned from,unsigned to) {check(nedge<128);edges[nedge++]=(IvnArmEdge){BASE+from,BASE+to};}
static void setup(unsigned duration,unsigned quantum,unsigned first) {
    memset(&w,0,sizeof(w));memset(&b,0,sizeof(b));memset(bytes,0xa5,SIZE);memset(state,IVN_KNOWN,SIZE);memset(perms,3,SIZE);
    memset(executed,0,SIZE);
    use_journal=wrapper_only=0;journal=(IvnEventJournal){journal_events,1024,0};
    memset(observed,0,sizeof(observed));memset(returned,0,sizeof(returned));memset(stores,0,sizeof(stores));memset(acks,0,sizeof(acks));retired=0;
    FILE* f=fopen(PORT_IMAGE,"rb");check(f!=NULL);check(fread(bytes,1,512,f)==512 && fgetc(f)==EOF);fclose(f);
    /* Real physically shared alias and unrelated opaque payload. */
    state[1800]=IVN_OPAQUE;memcpy(initial,bytes,SIZE);
    region=(IvnRegion){0x1000,SIZE,bytes,state,perms};w.regions=&region;w.region_count=1;
    w.maps=maps;w.map_count=4;w.targets=targets;w.target_count=2*(sizeof(rec)/sizeof(rec[0]));
    w.event_limit=IVN_MAX_EVENTS;w.time_limit=4000;w.turn_limit=4000;w.external_quiescent=1;
    w.quantum[0]=w.quantum[1]=quantum;w.next_cpu=first;
    w.ipc.known=IVALICE_IPC_KNOWN_ALL;w.ipc.event_limit=1000;
    w.ipc.count[0]=w.ipc.count[1]=1;w.ipc.queue[0][0]=17;w.ipc.queue[1][0]=19;
    w.ipc.interrupt_flags[0]=0x100;w.ipc.interrupt_flags[1]=0x200;initial_ipc=w.ipc;
    w.port_delay=(IvnPortDelaySite){IVN_PORT_DELAY_V1,1,BASE+400,1,31,0xdf03,duration};
    nedge=0;
    for(size_t i=0;i<sizeof(rec)/sizeof(rec[0]);++i) {
        unsigned p=rec[i].offset;
        if(p==292 || p==28)edge(p,448);
        else if(p==368)edge(p,452);
        else if(p==328)edge(p,384);
        else if(p==384)edge(p,400);
        else if(p==402)edge(p,332);
        else if(p==420 || p==436)edge(p,452);
        else edge(p,p+(rec[i].thumb?2:4));
        if(p==268)edge(p,256);if(p==288)edge(p,256);
        if(p==352)edge(p,340);if(p==364)edge(p,324);
        if(p==20)edge(p,8);
    }
    size_t count=sizeof(rec)/sizeof(rec[0]);check(count<64);
    for(unsigned c=0;c<2;++c) {
        maps[c*2]=(IvnMap){c,BASE,0x1000,SIZE,7};maps[c*2+1]=(IvnMap){c,ALIAS,0x1000,SIZE,7};
        IvaliceNativeCpuContext* p=&w.cpu[c];p->id=c;p->known=0xffff;p->cpsr=0xdf|IVN_V;p->flags_known=IVN_FLAGS;
        for(unsigned r=0;r<16;++r)p->r[r]=0x12340000u+c*0x100+r;
        p->r[4]=1;p->r[6]=duration;p->r[7]=(BASE+400)|1;p->r[8]=0x04000180;
        p->r[13]=BASE+0x280+c*0x200;p->r[14]=BASE+(c?452:448);p->r[15]=BASE+(c?320:256);
        if(c==1)p->known&=~(1u<<5); /* Must remain opaque through actual STM/LDM. */
        unsigned low=BASE+0x200+c*0x200;
        p->banks[0]=(IvnBank){p->r[13],p->r[14],3,0,0,low,low+128};
        p->banks[1]=(IvnBank){low+192,0xaaaa,3,0xeeee,1,low+128,low+192};
        p->banks[2]=(IvnBank){low+256,0xbbbb,3,0xffff,1,low+192,low+256};
        memcpy(initial_banks[c],p->banks,sizeof(p->banks));
        p->frame_limit=4;p->step_limit=2000;p->memory_limit=1000;p->delay_limit=3*duration;
        p->depth=1;p->frames[0]=(IvnFrame){c,p->r[14],31,p->r[13]};memcpy(initial_regs[c],p->r,sizeof(p->r));
        for(size_t i=0;i<count;++i) {
            void (*fn)(void)=NULL;const NdsDispatchEntry* table=c?g_dispatch_authored_cpu1:g_dispatch_authored_cpu0;
            unsigned length=c?g_dispatch_authored_cpu1_len:g_dispatch_authored_cpu0_len;
            for(unsigned j=0;j<length;++j)if(table[j].addr==BASE+rec[i].owner && table[j].thumb==rec[i].thumb)fn=table[j].fn;
            check(rec[i].offset>=448 || fn!=NULL);
            sites[c][i]=(IvnArmSite){BASE+rec[i].offset,rec[i].word,rec[i].reads,rec[i].writes,rec[i].flags,
                rec[i].kind,rec[i].registers,fn,rec[i].thumb};
            targets[c*count+i]=(IvnTarget){c,BASE+rec[i].offset,rec[i].thumb,31};
        }
        b.bank[c]=(IvnArmBank){c,c?port1_static:port0_static,sites[c],count,edges,nedge};
    }
    b.world=&w;b.reject=reject;b.compiled_bank_sha256[0]=port0_bank_sha256;b.compiled_bank_sha256[1]=port1_bank_sha256;
    b.compiled_site_sha256[0]=port0_site_sha256;b.compiled_site_sha256[1]=port1_site_sha256;
    b.port_bank_sha256=PORT_BANK_SHA256;b.port_site_sha256=PORT_SITE_SHA256;b.port_pc_convention=1;
    ok(ivn_prepare(&w));
}
/* Observations only: no communication, register semantics or instruction counts
 * synthesized here. The bridge owns exactly one compiled retirement. */
static IvnResult step(IvnWorld* world,unsigned c,void* arg) {
    (void)arg;check(world==&w);unsigned pc=w.cpu[c].r[15],round=w.cpu[c].r[4];
    if(use_journal) {IvnResult z=ivn_journal_drain(&journal,&w);if(z!=IVN_OK)return z;}
    IvaliceNativeCpuContext peer=w.cpu[c^1];uint64_t cyc=b.cycles[c^1];uint32_t path=b.path_hash[c^1];
    IvnResult z=ivn_arm_step(&b,c);if(z!=IVN_OK)return z;++retired;
    memset(executed+pc-BASE,1,(pc==BASE+400 || pc==BASE+402)?2:4);
    check(!memcmp(&peer,&w.cpu[c^1],sizeof(peer)) && cyc==b.cycles[c^1] && path==b.path_hash[c^1]);
    if(pc==BASE+402) {check(round>=1 && round<=3);returned[round-1]=retired;check(w.cpu[1].depth==1 && w.cpu[1].r[15]==BASE+332);}
    if(pc==BASE+336) {check(returned[round-1]);stores[round-1]=retired;}
    if(c==0 && pc==BASE+268 && w.cpu[c].r[15]==BASE+272) {check(stores[round-1]);observed[round-1]=retired;}
    if(c==0 && pc==BASE+276) {check(observed[round-1]);acks[round-1]=retired;}
    if(w.cpu[c].r[15]==BASE+(c?452:448)) {check(!w.cpu[c].depth);memset(executed+(c?452:448),1,4);w.cpu[c].halted=1;}
    if(wrapper_only && c==1 && pc==BASE+402)w.cpu[c].halted=1;
    return IVN_OK;
}
static void final_check(unsigned duration) {
    check(w.turns==w.cpu[0].steps+w.cpu[1].steps && w.turns==retired && w.now==w.turns);
    check(w.cpu[0].steps>30 && w.cpu[1].steps>=50 && b.cycles[0] && b.cycles[1] && b.path_hash[0] && b.path_hash[1]);
    check(b.compiled_instructions[0]==w.cpu[0].steps && b.compiled_instructions[1]==w.cpu[1].steps);
    check(w.cpu[1].delay_used==3*duration && !w.port_pending.active);
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext* p=&w.cpu[c];check(p->halted && !p->blocked && !p->depth && !p->deadline);
        check(p->r[4]==4 && p->r[1]==0x300 && p->r[3]==3 && p->r[13]==initial_regs[c][13]);
        check(p->r[15]==BASE+(c?452:448) && p->cpsr==(0xdf|IVN_Z|IVN_C) && p->flags_known==IVN_FLAGS);
        uint32_t known=c?(0xffffu&~(0x100fu|32u))|0xau:0xffffu;check(p->known==known);
        for(unsigned r=0;r<16;++r)if((p->known&(1u<<r)) && r!=1 && r!=3 && r!=4 && r!=14 && r!=15)check(p->r[r]==initial_regs[c][r]);
        check(p->r[14]==(c?BASE+332:initial_regs[c][14]));
        check(p->banks[0].sp==initial_regs[c][13] && p->banks[1].known==3 && p->banks[1].spsr_known==1);
        check(p->banks[2].known==(c?1u:3u) && p->banks[2].spsr_known==(c?0u:1u));
        IvnBank expected[3];memcpy(expected,initial_banks[c],sizeof(expected));
        if(c) {expected[2].known&=~2u;expected[2].spsr_known=0;}
        check(!memcmp(expected,p->banks,sizeof(expected)));
    }
    for(unsigned i=0;i<SIZE;++i) {
        check(perms[i]==(executed[i]?(IVN_R|IVN_X):(IVN_R|IVN_W)));
        if(i>=0x478 && i<0x480)continue;
        check(bytes[i]==initial[i] && state[i]==(i==1800?IVN_OPAQUE:IVN_KNOWN));
    }
    check(!memcmp(state+0x478,"\2\2\2\2\1\1\1\1",8));
    uint32_t root=0;for(unsigned i=0;i<4;++i)root|=(uint32_t)bytes[0x47c+i]<<(8*i);check(root==BASE+452);
    check(w.ipc.sync[0]==0x300 && w.ipc.sync[1]==0x300 && w.ipc.events>6);
    IvaliceIpcState normalized=w.ipc;normalized.sync[0]=normalized.sync[1]=0;normalized.events=0;
    check(!memcmp(&normalized,&initial_ipc,sizeof(normalized)));
    unsigned begin=0,end=0,ret=0,io_write=0,accesses[2]={0};uint64_t begin_time[3]={0};
    size_t event_count=use_journal?journal.count:w.event_count;IvnEvent* events=use_journal?journal.events:w.events;
    for(size_t i=0;i<event_count;++i) {
        IvnEvent* e=&events[i];
        if(e->kind==IVN_IO_READ || e->kind==IVN_IO_WRITE)++accesses[e->cpu];
        if(e->kind==IVN_DELAY_BEGIN) {check(e->cpu==1 && e->pc==BASE+400 && e->a==duration && begin==end && begin<3);begin_time[begin++]=e->time;}
        if(e->kind==IVN_DELAY_END) {check(end<begin && e->time==begin_time[end]+duration && e->a==BASE+402);++end;}
        if(e->kind==IVN_RETURNED && e->pc==BASE+402) {check(ret<end && e->a==BASE+332 && e->b==2);++ret;}
        if(e->kind==IVN_IO_WRITE) {check(e->a==0x04000180 && e->b==(io_write/2+1)*256);check(e->cpu==(io_write%2?0u:1u));check(ret>=io_write/2+1);++io_write;}
    }
    check(begin==3 && end==3 && ret==3 && io_write==6);
    check(w.cpu[0].memory_ops==accesses[0] && w.cpu[1].memory_ops==accesses[1]+4);
    for(unsigned i=0;i<3;++i)check(returned[i]<stores[i] && stores[i]<observed[i] && observed[i]<acks[i]);
}
static void at_request(void) {for(unsigned i=0;i<4;++i)ok(ivn_arm_step(&b,1));check(w.cpu[1].r[15]==BASE+400 && w.cpu[1].depth==2);}
static IvnResult segment_step(IvnWorld* world,unsigned c,void* arg) {
    (void)arg;check(world==&w);ok(ivn_journal_drain(&journal,&w));
    IvaliceNativeCpuContext peer=w.cpu[c^1];
    IvnResult z=ivn_arm_step(&b,c);
    check(!memcmp(&peer,&w.cpu[c^1],sizeof(peer)));return z;
}
static IvnResult segment_false_done(IvnWorld* world,unsigned c,void* arg) {(void)world;(void)c;(void)arg;return IVN_DONE;}
static IvnResult segment_false_progress(IvnWorld* world,unsigned c,void* arg) {(void)world;(void)c;(void)arg;return IVN_OK;}
static void segment_checks(void) {
    const IvnNativeStep callbacks[2]={segment_step,segment_step};const unsigned qs[]={1,2,4};
    for(unsigned first=0;first<2;++first)for(unsigned q=0;q<3;++q) {
        setup(100,qs[q],first);at_request();w.now=37;w.turns=91;
        IvnWorld entry=w;IvnArmBridge old=b;uint8_t bb[SIZE],ss[SIZE],pp[SIZE];
        memcpy(bb,bytes,SIZE);memcpy(ss,state,SIZE);memcpy(pp,perms,SIZE);
        IvnNativeSegment plan={1,1,first,qs[q],0,BASE+268};
        check(ivn_run_segment(&w,callbacks,NULL,&plan)==IVN_DONE);ok(ivn_journal_drain(&journal,&w));
        check(w.now==41 && w.turns==95 && w.cpu[1].deadline==137 && w.cpu[1].continuation==BASE+402);
        check(w.cpu[0].r[15]==BASE+268 && w.cpu[1].r[15]==BASE+400 && !w.cpu[0].halted && !w.cpu[1].halted);
        check(!w.cpu[0].blocked && w.cpu[1].blocked && w.port_pending.active && w.cpu[1].delay_used==100);
        IvaliceNativeCpuContext expected[2];memcpy(expected,entry.cpu,sizeof(expected));
        expected[0].r[3]=0;expected[0].r[15]=BASE+268;expected[0].cpsr=0xdf|IVN_N;
        expected[0].steps+=3;expected[0].memory_ops+=1;
        expected[1].steps+=1;expected[1].blocked=1;expected[1].deadline=137;
        expected[1].continuation=BASE+402;expected[1].delay_used=100;
        check(!memcmp(expected,w.cpu,sizeof(expected)));
        IvaliceIpcState expected_ipc=entry.ipc;++expected_ipc.events;
        check(!memcmp(&expected_ipc,&w.ipc,sizeof(w.ipc)));
        IvnPortDelayPending pending={0};pending.active=1;pending.depth=entry.cpu[1].depth;
        pending.sp=entry.cpu[1].r[13];pending.lr=entry.cpu[1].r[14];pending.control=entry.cpu[1].cpsr&255;
        memcpy(pending.frames,entry.cpu[1].frames,pending.depth*sizeof(IvnFrame));
        check(!memcmp(&pending,&w.port_pending,sizeof(pending)));
        for(unsigned k=256;k<268;++k)pp[k]=IVN_R|IVN_X;
        for(unsigned k=400;k<404;++k)pp[k]=IVN_R|IVN_X;
        check(!memcmp(bb,bytes,SIZE) && !memcmp(ss,state,SIZE) && !memcmp(pp,perms,SIZE));
        check(journal.count==entry.event_count+2 && !w.event_count);
        for(unsigned j=0;j<entry.event_count;++j)check(!memcmp(&journal.events[j],&entry.events[j],sizeof(IvnEvent)));
        IvnEvent* event=&journal.events[entry.event_count];
        check(event->kind==IVN_DELAY_BEGIN && event->cpu==1 && event->pc==BASE+400 && event->a==100 && event->b==1 && event->time==37);
        event=&journal.events[entry.event_count+1];
        check(event->kind==IVN_IO_READ && event->cpu==0 && event->pc==BASE+256 && event->a==0x04000180 && event->b==0 && event->time==38);
        check(b.compiled_instructions[0]==old.compiled_instructions[0]+3 && b.compiled_instructions[1]==old.compiled_instructions[1]+1);
        for(unsigned c=0;c<2;++c) {
            uint32_t hash=old.path_hash[c];unsigned pcs[]={c?400:256,260,264};
            for(unsigned j=0;j<(c?1u:3u);++j)hash=(hash^(BASE+pcs[j]))*16777619u;
            check(b.path_hash[c]==hash);
        }
    }
    setup(100,1,0);at_request();
    IvnNativeSegment plan={1,1,0,1,0,BASE+268};
    {IvnWorld before=w;plan.first=2;check(ivn_run_segment(&w,callbacks,NULL,&plan)==IVN_INVALID && !memcmp(&before,&w,sizeof(w)));plan.first=0;}
    {IvnWorld before=w;w.cpu[0].blocked=1;before=w;check(ivn_run_segment(&w,callbacks,NULL,&plan)==IVN_INVALID && !memcmp(&before,&w,sizeof(w)));w.cpu[0].blocked=0;}
    {const IvnNativeStep bad[2]={segment_false_done,segment_false_done};check(ivn_run_segment(&w,bad,NULL,&plan)==IVN_INVALID);}
    {const IvnNativeStep bad[2]={segment_false_progress,segment_false_progress};check(ivn_run_segment(&w,bad,NULL,&plan)==IVN_INVALID);}
    setup(100,1,0);at_request();w.cpu[0].step_limit=w.cpu[0].steps+2;
    check(ivn_run_segment(&w,callbacks,NULL,&plan)==IVN_LIMIT && w.port_pending.active && w.now< w.cpu[1].deadline);
    setup(100,1,0);at_request();w.cpu[0].known&=~(1u<<8);
    check(ivn_run_segment(&w,callbacks,NULL,&plan)==IVN_UNKNOWN_VALUE && w.port_pending.active);
}
/* Core API rejected requests are byte-for-byte atomic across all state and
 * physical memory. Bridge-level rejections also preserve sealing permissions. */
static void unchanged(IvnResult expected,int through_bridge) {
    IvnWorld before=w;uint8_t bb[SIZE],ss[SIZE],pp[SIZE];memcpy(bb,bytes,SIZE);memcpy(ss,state,SIZE);memcpy(pp,perms,SIZE);
    IvnResult z=through_bridge?ivn_arm_step(&b,1):ivn_port_delay_begin(&w,1,3);check(z==expected);
    check(!memcmp(&before,&w,sizeof(w)) && !memcmp(bb,bytes,SIZE) && !memcmp(ss,state,SIZE) && !memcmp(pp,perms,SIZE));
}
static void (*uncorrupted)(void);
static int corrupt_delta;
static void corrupt_counter(void) {uncorrupted();if(corrupt_delta<0)--g_insn_count[1];else ++g_insn_count[1];}
int main(int argc,char** argv) {
    if(argc==2 && !strcmp(argv[1],"--segment")) {segment_checks();puts("NATIVE_SEGMENT_PASS cases=6 original_execution=0");return 0;}
    if(argc>1 && !strcmp(argv[1],"--journal")) {
        const IvnNativeStep callbacks[2]={step,step};unsigned cases=0;
        const unsigned qs[]={1,2,4};
        for(unsigned first=0;first<2;++first)for(unsigned q=0;q<3;++q) {
            setup(512,qs[q],first);use_journal=1;w.event_limit=8;
            check(ivn_run_counted(&w,callbacks,NULL)==IVN_DONE);ok(ivn_journal_drain(&journal,&w));
            check(journal.count>IVN_MAX_EVENTS && !w.event_count);final_check(512);++cases;
        }
        setup(512,1,0);use_journal=1;w.event_limit=8;journal.capacity=16;
        check(ivn_run_counted(&w,callbacks,NULL)==IVN_LIMIT && !acks[0] && !w.cpu[0].halted && !w.cpu[1].halted);
        setup(512,1,1);
        for(unsigned i=0;i<4;++i) {ok(step(&w,1,NULL));++w.turns;ok(ivn_advance(&w,w.now+1));}
        check(w.cpu[1].r[15]==BASE+400);uint8_t before_bytes[SIZE],before_state[SIZE];
        memcpy(before_bytes,bytes,SIZE);memcpy(before_state,state,SIZE);
        w.cpu[0].halted=1;use_journal=wrapper_only=1;w.event_limit=8;
        check(ivn_run_counted(&w,callbacks,NULL)==IVN_DONE);ok(ivn_journal_drain(&journal,&w));
        check(w.turns==6 && w.cpu[1].steps==6 && w.now==517 && w.cpu[1].depth==1 && journal.count==5);
        check(journal.events[2].kind==IVN_DELAY_BEGIN && journal.events[2].time==4 && journal.events[3].kind==IVN_DELAY_END && journal.events[3].time==516 && journal.events[4].kind==IVN_RETURNED);
        check(!memcmp(before_bytes,bytes,SIZE) && !memcmp(before_state,state,SIZE) && !memcmp(&initial_ipc,&w.ipc,sizeof(w.ipc)));
        printf("PORT_JOURNAL_PASS translated_cases=%u capacity_rejection=1 idle_wrapper=1\n",cases);return 0;
    }
    if(argc>1) {
        setup(4,1,0);at_request();
        if(!strcmp(argv[1],"--missing-charge") || !strcmp(argv[1],"--double-charge")) {
            for(size_t i=0;i<b.bank[1].site_count;++i)if(sites[1][i].pc==BASE+400) {
                uncorrupted=sites[1][i].fn;sites[1][i].fn=corrupt_counter;
            }
            corrupt_delta=!strcmp(argv[1],"--missing-charge")?-1:1;ok(ivn_arm_step(&b,1));return 2;
        }
        ok(ivn_arm_step(&b,1));ok(ivn_advance(&w,w.cpu[1].deadline));
        if(!strcmp(argv[1],"--bad-return")) {w.cpu[1].frames[1].tag+=4;ok(ivn_arm_step(&b,1));}
        ok(ivn_arm_step(&b,1));
        if(!strcmp(argv[1],"--uninitialized")) {w.cpu[1].r[15]=BASE+340;w.cpu[1].r[8]=ALIAS+1800;ok(ivn_arm_step(&b,1));}
        return 2;
    }
    const unsigned durations[]={1,4,10},quanta[]={1,2,4};unsigned cases=0;
    const IvnNativeStep steps[2]={step,step};
    for(unsigned d=0;d<3;++d)for(unsigned q=0;q<3;++q)for(unsigned first=0;first<2;++first) {
        setup(durations[d],quanta[q],first);check(ivn_run_counted(&w,steps,NULL)==IVN_DONE);final_check(durations[d]);++cases;
    }
    setup(4,1,0);at_request();w.cpu[1].known&=~1u;unchanged(IVN_UNKNOWN_VALUE,1);
    setup(4,1,0);at_request();w.cpu[1].known&=~(1u<<13);unchanged(IVN_UNKNOWN_VALUE,1);
    setup(4,1,0);at_request();w.cpu[1].known&=~(1u<<14);unchanged(IVN_UNKNOWN_VALUE,1);
    setup(4,1,0);at_request();w.cpu[1].r[0]=0;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();w.cpu[1].r[0]=0x80000000u;unchanged(IVN_UNSUPPORTED,1);
    /* Existing positives accept input==max_ticks. Change ONLY the per-call cap;
     * aggregate/time allowance remains sufficient. */
    setup(4,1,0);at_request();w.port_delay.max_ticks=3;unchanged(IVN_LIMIT,1);
    /* An intermediate stop preserves the request instead of completing it. */
    setup(4,1,0);at_request();ok(ivn_arm_step(&b,1));
    { IvnWorld expected=w;uint8_t bb[SIZE],ss[SIZE],pp[SIZE];
      memcpy(bb,bytes,SIZE);memcpy(ss,state,SIZE);memcpy(pp,perms,SIZE);
      check(w.port_pending.active && w.cpu[1].blocked && w.cpu[1].deadline==w.now+4 && w.cpu[1].continuation==BASE+402);
      expected.now+=2;ok(ivn_advance(&w,expected.now));
      check(!memcmp(&expected,&w,sizeof(w)) && !memcmp(bb,bytes,SIZE) && !memcmp(ss,state,SIZE) && !memcmp(pp,perms,SIZE)); }
    setup(4,1,0);at_request();w.cpu[1].delay_limit=3;unchanged(IVN_LIMIT,1);
    setup(4,1,0);at_request();w.time_limit=3;unchanged(IVN_LIMIT,1);
    setup(4,1,0);at_request();w.event_limit=w.event_count+1;unchanged(IVN_LIMIT,1);
    setup(4,1,0);at_request();w.cpu[1].step_limit=w.cpu[1].steps;unchanged(IVN_LIMIT,1);
    setup(4,1,0);at_request();b.port_bank_sha256=PORT_SITE_SHA256;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();b.port_site_sha256=PORT_BANK_SHA256;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();b.port_pc_convention=0;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();b.bank[1].compiled_cpu=port0_static;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();w.cpu[1].cpsr&=~32u;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();w.cpu[1].cpsr=(w.cpu[1].cpsr&~31u)|19;w.cpu[1].r[13]=w.cpu[1].banks[2].sp;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();w.cpu[1].frames[0].mode=19;w.cpu[1].frames[0].sp=w.cpu[1].banks[2].sp;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();w.cpu[1].frames[1].tag+=4;unchanged(IVN_RETURN,1);
    setup(4,1,0);at_request();w.cpu[1].r[14]=BASE+460;w.cpu[1].frames[1].tag=BASE+460;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();bytes[400]^=1;unchanged(IVN_MEMORY,1);
    setup(4,1,0);at_request();bytes[402]^=1;unchanged(IVN_MEMORY,1);
    setup(4,1,0);at_request();w.cpu[1].r[15]+=2;unchanged(IVN_UNSUPPORTED,0);
    setup(4,1,0);at_request();w.port_delay.version=0;unchanged(IVN_UNSUPPORTED,1);
    setup(4,1,0);at_request();
    {size_t i=b.bank[1].site_count;sites[1][i]=sites[1][i-4];check(sites[1][i].pc==BASE+400);++b.bank[1].site_count;unchanged(IVN_UNSUPPORTED,1);}
    setup(4,1,0);at_request();
    {IvnWorld before=w;check(ivn_port_delay_begin(&w,0,3)==IVN_UNSUPPORTED && !memcmp(&before,&w,sizeof(w)));
     check(ivn_port_delay_begin(&w,1,4)==IVN_UNSUPPORTED && !memcmp(&before,&w,sizeof(w)));}
    {IvnWorld before=w;check(ivn_bx_return(&w,1)==IVN_RETURN && !memcmp(&before,&w,sizeof(w)));}
    /* No API guest-memory effects, even with live opaque saves and aliases. */
    {uint8_t bb[SIZE],ss[SIZE],pp[SIZE];IvaliceIpcState ipc=w.ipc;IvaliceNativeCpuContext before=w.cpu[1];
     memcpy(bb,bytes,SIZE);memcpy(ss,state,SIZE);memcpy(pp,perms,SIZE);ok(ivn_port_delay_begin(&w,1,3));
     unchanged(IVN_BLOCKED,0);ok(ivn_advance(&w,w.cpu[1].deadline));
     check(w.cpu[1].depth==before.depth && !memcmp(w.cpu[1].frames,before.frames,sizeof(before.frames)));
     check(!memcmp(bb,bytes,SIZE) && !memcmp(ss,state,SIZE) && !memcmp(pp,perms,SIZE) && !memcmp(&ipc,&w.ipc,sizeof(ipc)));
     check(w.cpu[1].flags_known==0 && (w.cpu[1].known&0x100f)==0);unsigned ec=w.event_count;
     for(unsigned r=0;r<=12;++r)if((1u<<r)&0x100fu) {uint32_t v;check(ivn_read_reg(&w,1,r,&v)==IVN_UNKNOWN_VALUE);}
     for(unsigned bit=28;bit<=31;++bit) {uint32_t v;check(ivn_read_flags(&w,1,1u<<bit,&v)==IVN_UNKNOWN_VALUE);}
     ok(ivn_advance(&w,w.now));check(w.event_count==ec); /* idempotent clock, no duplicate completion */
     ok(ivn_write_flags(&w,1,IVN_N|IVN_Z,IVN_Z));check(w.cpu[1].flags_known==(IVN_N|IVN_Z));
     w.cpu[1].r[15]=BASE+416;w.cpu[1].cpsr&=~32u;unchanged(IVN_UNKNOWN_VALUE,1);
     w.cpu[1].r[15]=BASE+432;unchanged(IVN_UNKNOWN_VALUE,1);
     uint32_t v=0;check(ivn_read_flags(&w,1,IVN_C,&v)==IVN_UNKNOWN_VALUE);
     check(ivn_write_memory(&w,1,ALIAS+400,2,0)==IVN_MEMORY); /* veneer sealed the same physical bytes */
    }
    setup(4,1,0);at_request();ok(ivn_arm_step(&b,1));w.cpu[1].frames[0].tag+=4;
    {IvnWorld before=w;check(ivn_advance(&w,w.cpu[1].deadline)==IVN_RETURN && !memcmp(&before,&w,sizeof(w)));}
    setup(4,1,0);at_request();ok(ivn_arm_step(&b,1));
    {IvnWorld before=w;check(ivn_write_memory(&w,0,ALIAS+400,2,0)==IVN_MEMORY && !memcmp(&before,&w,sizeof(w)));}
    {IvnWorld before=w;check(ivn_write_memory(&w,0,ALIAS+402,2,0)==IVN_MEMORY && !memcmp(&before,&w,sizeof(w)));}
    setup(4,1,0);at_request();ok(ivn_arm_step(&b,1));w.event_limit=w.event_count;
    {IvnWorld before=w;check(ivn_advance(&w,w.cpu[1].deadline)==IVN_LIMIT && !memcmp(&before,&w,sizeof(w)));}
    setup(4,1,0);at_request();ok(ivn_arm_step(&b,1));w.port_pending.active=0;
    {IvnWorld before=w;check(ivn_advance(&w,w.cpu[1].deadline)==IVN_INVALID && !memcmp(&before,&w,sizeof(w)));}
    /* No-response and stale phase fixtures may not manufacture a reply. */
    setup(4,1,0);w.cpu[1].halted=1;w.turn_limit=100;check(ivn_run_counted(&w,steps,NULL)==IVN_LIMIT && !acks[0]);
    setup(4,1,0);w.cpu[1].halted=1;w.cpu[0].r[15]=BASE;w.ipc.sync[1]=0x100;w.turn_limit=100;
    check(ivn_run_counted(&w,steps,NULL)==IVN_LIMIT && w.cpu[0].r[4]==1 && w.ipc.sync[0]==0 && !acks[0]);
    setup(4,1,0);w.cpu[0].halted=1;w.ipc.sync[0]=0x300;w.turn_limit=200;check(ivn_run_counted(&w,steps,NULL)==IVN_LIMIT && !acks[0] && !acks[1]);
    printf("PORT_DELAY_PASS translated_protocol_cases=%u api=IvalicePortDelayV1 original_execution=0\n",cases);return 0;
}
