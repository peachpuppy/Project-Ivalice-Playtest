/* Executes only six synthetic translated sites, never private game code. */
#include "ivalice_native_caller_exchange.h"
#include "ivalice_native_checked_bus.h"
#include "runtime_arm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "caller_exchange_oracle.inc"
extern const IvnCallerExchangePackage authored_caller_exchange_package;
#define SIZE 65536u
static unsigned assertions,positives,controls;
static void check_at(int yes,unsigned line){++assertions;if(!yes){fprintf(stderr,"CALLER_EXCHANGE_MISMATCH line=%u\n",line);exit(2);}}
#define check(x) check_at((x),__LINE__)
#define ok(x) check((x)==IVN_OK)
static uint8_t bytes[SIZE],states[SIZE],permissions[SIZE];
static IvnEvent history[512];static IvnArmBridge bridge;
static void reject(const char* why){fprintf(stderr,"UNEXPECTED_CALLER_EXCHANGE_REJECT %s\n",why);exit(86);}
static void setup(IvnStateCopy* a,unsigned index,unsigned q,unsigned first,unsigned remaining) {
    const uint32_t* row=oracle_cases[index];const IvnCallerExchangePackage* p=&authored_caller_exchange_package;
    IvnWorld w={0};memset(&bridge,0,sizeof(bridge));memset(bytes,0xa5,sizeof(bytes));
    memset(states,IVN_KNOWN,sizeof(states));memset(permissions,IVN_R|IVN_W,sizeof(permissions));
    FILE* input=fopen(CALLER_EXCHANGE_IMAGE,"rb");check(input!=NULL);
    check(fread(bytes,1,0x5004,input)==0x5004 && fgetc(input)==EOF);fclose(input);
    for(unsigned i=0;i<4;++i)bytes[0x8000+i]=(uint8_t)(row[4]>>(8*i));
    IvnRegion region={0x1000,SIZE,bytes,states,permissions};
    IvnMap maps[3]={{0,0x1000,0x1000,SIZE,7},{0,0x101000,0x1000,SIZE,7},{1,0x1000,0x1000,SIZE,7}};
    w.regions=&region;w.region_count=1;w.maps=maps;w.map_count=3;
    w.targets=p->origin.targets;w.target_count=p->origin.count;
    for(unsigned i=0;i<p->origin.count;++i)memset(permissions+p->origin.targets[i].pc-0x1000,IVN_R|IVN_X,p->origin.targets[i].thumb?2:4);
    w.now=100;w.time_limit=1000;w.turn_limit=1000;w.quantum[0]=w.quantum[1]=q;
    w.next_cpu=first;w.remaining=remaining;w.external_quiescent=1;w.event_limit=IVN_MAX_EVENTS;
    w.ipc.known=IVALICE_IPC_KNOWN_ALL;w.ipc.event_limit=999;
    for(unsigned cpu=0;cpu<2;++cpu) {
        IvaliceNativeCpuContext* c=w.cpu+cpu;c->id=cpu;c->known=cpu?0xf7ff:row[2];
        c->flags_known=cpu?IVN_N:row[1];c->cpsr=cpu?0xff:row[0];
        for(unsigned j=0;j<16;++j)c->r[j]=0xa0000000+j*0x101+cpu*0x10000;
        c->r[13]=cpu?0xb000:0x8000;c->r[14]=cpu?0x6003:0xa0000e0e;c->r[15]=cpu?0x6000:0x1000;
        c->depth=5;c->frame_limit=8;c->steps=20+cpu;c->step_limit=c->steps+6;
        c->memory_ops=7+cpu;c->memory_limit=c->memory_ops+2;c->delay_used=3+cpu;c->delay_limit=1024;
        c->banks[0]=(IvnBank){c->r[13]+0x20,c->r[14]^17u,3,0x87654321,0,cpu?0xa000:0x7000,cpu?0xc000:0x8800};
        c->banks[1]=(IvnBank){0xdead1234,0x88776655,0,0xfedcba98,0,0,4};
        c->banks[2]=(IvnBank){cpu?0xc300:0x9300,0x12345678,1,0x98765432,0,cpu?0xc200:0x9200,cpu?0xc300:0x9300};
        for(unsigned f=0;f<5;++f)c->frames[f]=(IvnFrame){cpu,cpu?0x6003:0x1010,31,c->r[13]+16*f};
        c->frames[5]=(IvnFrame){61,62,63,64};c->frames[7]=(IvnFrame){71,72,73,74};
    }
    w.cpu[0].r[0]=row[6];w.cpu[0].r[8]=0x9000;w.cpu[0].r[9]=row[5];
    w.cpu[1].blocked=1;w.cpu[1].deadline=1000;w.cpu[1].continuation=0x6002;
    w.port_delay=(IvnPortDelaySite){1,1,0x6000,1,31,0xdf03,1024};
    w.port_pending.active=1;w.port_pending.depth=5;w.port_pending.sp=0xb000;w.port_pending.lr=0x6003;w.port_pending.control=255;
    memcpy(w.port_pending.frames,w.cpu[1].frames,5*sizeof(IvnFrame));w.port_pending.frames[7]=(IvnFrame){81,82,83,84};
    for(unsigned i=0;i<IVN_MAX_EVENTS;++i)w.events[i]=(IvnEvent){91,92,93,94+i,95,96};
    for(unsigned i=0;i<512;++i)history[i]=(IvnEvent){i<3?IVN_IO_READ:101,i<3?0:102,103,104+i,105,i<3?99:UINT64_C(0xfedcba9876543210)};
    states[0x7500]=IVN_UNKNOWN;states[0x7501]=IVN_OPAQUE;
    ok(ivn_prepare(&w));w.turns=80;w.next_cpu=first;w.remaining=remaining;
    IvnEventJournal j={history,512,3};ok(ivn_state_copy(a,&w,&j));memcpy(a->events,history,sizeof(history));
    bridge.world=&a->world;bridge.reject=reject;
}
static void scalar_oracle(const IvnStateCopy* a,unsigned index,unsigned expected_remaining) {
    const uint32_t* row=oracle_cases[index];const IvaliceNativeCpuContext* c=a->world.cpu;
    check(c->cpsr==row[0] && c->flags_known==row[1] && c->known==row[3]);
    for(unsigned i=0;i<16;++i) {
        uint32_t value=0xa0000000+i*0x101;
        if(i==0)value=row[4];if(i==1 || i==8)value=0x9000;if(i==5)value=row[6];
        if(i==9)value=row[5];if(i==13)value=0x8000;if(i>=14)value=0x1010;
        check(c->r[i]==value);
    }
    for(unsigned i=0;i<4;++i)check(a->regions[0].bytes[0x8000+i]==(uint8_t)(row[5]>>(8*i)));
    check(c->depth==5 && c->frames[5].cpu==0 && c->frames[5].tag==0x1010 && c->frames[5].mode==31 && c->frames[5].sp==0x8000);
    check(a->journal.count==5 && a->world.event_count==0);
    const IvnEvent* call=a->events+3;const IvnEvent* ret=a->events+4;
    check(call->kind==IVN_CALL && call->pc==0x100c && call->a==0x2000 && call->b==0x1010 && call->time==103);
    check(ret->kind==IVN_RETURNED && ret->pc==0x2004 && ret->a==0x1010 && ret->b==6 && ret->time==105);
    check(a->world.now==106 && a->world.turns==86 && c->steps==26 && c->memory_ops==9);
    check(a->world.next_cpu==0 && a->world.remaining==expected_remaining);
}
static void positive(unsigned index,unsigned q,unsigned first,unsigned remaining,unsigned expected_remaining) {
    IvnStateCopy a={0};setup(&a,index,q,first,remaining);
    ok(ivn_caller_exchange_admit(&a,&bridge,&authored_caller_exchange_package));
    check(ivn_caller_exchange_run(&a,&bridge,&authored_caller_exchange_package)==IVN_DONE);
    scalar_oracle(&a,index,expected_remaining);
    check(bridge.compiled_instructions[0]==6 && bridge.compiled_instructions[1]==0);
    ok(ivn_state_guards(&a));ivn_state_release(&a);++positives;
}
static void bus_controls(void) {
    /* Access named globals individually: no dependency on private ABI type names. */
    for(unsigned fault=0;fault<7;++fault) {
        IvnStateCopy a={0},before={0};setup(&a,0,4,0,3);
        ok(ivn_caller_exchange_admit(&a,&bridge,&authored_caller_exchange_package));
        ok(ivn_state_copy(&before,&a.world,&a.journal));memcpy(before.events,a.events,sizeof(history));
        IvnArmBridge old=bridge;uint8_t poison=0;
#define WINDOW(i,w) if(fault==(i))(w).data=&poison
        WINDOW(0,g_busf_main);WINDOW(1,g_busf_itcm);WINDOW(2,g_busf_dtcm);
        WINDOW(3,g_busf_wram_lo[0]);WINDOW(4,g_busf_wram_lo[1]);
        WINDOW(5,g_busf_wram_hi[0]);WINDOW(6,g_busf_wram_hi[1]);
#undef WINDOW
        check(!ivn_checked_bus_inert());check(ivn_caller_exchange_run(&a,&bridge,&authored_caller_exchange_package)!=IVN_DONE);
        check(!ivn_checked_bus_inert()); /* Rejection must not repair the poisoned window. */
        check(!memcmp(&old,&bridge,sizeof(bridge)));ok(ivn_state_equal(&a.world,&a.journal,&before.world,&before.journal));
        check(!memcmp(a.events,before.events,sizeof(history)));
        g_busf_main.data=g_busf_itcm.data=g_busf_dtcm.data=NULL;
        g_busf_wram_lo[0].data=g_busf_wram_lo[1].data=NULL;g_busf_wram_hi[0].data=g_busf_wram_hi[1].data=NULL;
        ivn_state_release(&before);ivn_state_release(&a);++controls;
    }
}
static void reserved_copy_control(void) {
    IvnStateCopy a={0},reserved={0},before={0};setup(&a,0,4,0,3);
    ok(ivn_caller_exchange_admit(&a,&bridge,&authored_caller_exchange_package));
    ok(ivn_state_copy(&reserved,&a.world,&a.journal));memcpy(reserved.events,a.events,sizeof(history));
    reserved.world.cpu[0].r[7]^=1; /* Valid independent storage, wrong H contents. */
    ok(ivn_state_copy(&before,&reserved.world,&reserved.journal));memcpy(before.events,reserved.events,sizeof(history));
    Ixg6InputWitnessProposal witness={0x9000,0x9000,oracle_cases[0][4],oracle_cases[0][5],oracle_cases[0][6]};
    check(ivn_caller_exchange_expected(&a,&reserved,&authored_caller_exchange_package,&witness)!=IVN_OK);
    ok(ivn_state_equal(&reserved.world,&reserved.journal,&before.world,&before.journal));
    check(!memcmp(reserved.events,before.events,sizeof(history)));
    check(!bridge.compiled_instructions[0] && !bridge.compiled_instructions[1]);
    ivn_state_release(&before);ivn_state_release(&reserved);ivn_state_release(&a);++controls;
}
static void peer_control_fixture(IvnStateCopy* a) {
    setup(a,1,4,1,3);
    /* Source-supported pending peer: System/Thumb,IRQ/FIQ unmasked,IME0.
     * This changes only an authored INPUT fixture,never a live guest state. */
    a->world.cpu[1].cpsr&=~0xc0u;a->world.port_pending.control&=~0xc0u;
    check((a->world.cpu[1].cpsr&255u)==0x3fu && a->world.port_pending.control==0x3fu);
}
static void peer_control_positive(void) {
    IvnStateCopy a={0};peer_control_fixture(&a);
    ok(ivn_caller_exchange_admit(&a,&bridge,&authored_caller_exchange_package));
    check(ivn_caller_exchange_run(&a,&bridge,&authored_caller_exchange_package)==IVN_DONE);
    scalar_oracle(&a,1,2);check((a.world.cpu[1].cpsr&255u)==0x3fu);
    check(a.world.port_pending.control==0x3fu && a.world.cpu[1].blocked && a.world.port_pending.active);
    check(bridge.compiled_instructions[0]==6 && !bridge.compiled_instructions[1]);
    ivn_state_release(&a);++positives;
}
static void peer_control_controls(void) {
    const IvnResult result[4]={IVN_RETURN,IVN_UNSUPPORTED,IVN_LIMIT,IVN_UNSUPPORTED};
    for(unsigned fault=0;fault<4;++fault) {
        IvnStateCopy a={0},before={0};peer_control_fixture(&a);
        if(fault==0)a.world.port_pending.control^=128u;
        if(fault==1)a.world.ipc.master_enable[1]=1;
        if(fault==2)a.world.cpu[1].deadline=a.world.now+6;
        if(fault==3)a.world.cpu[0].cpsr&=~128u;
        ok(ivn_state_copy(&before,&a.world,&a.journal));memcpy(before.events,a.events,sizeof(history));
        IvnArmBridge old=bridge;check(ivn_caller_exchange_admit(&a,&bridge,&authored_caller_exchange_package)==result[fault]);
        ok(ivn_state_equal(&a.world,&a.journal,&before.world,&before.journal));
        check(!memcmp(a.events,before.events,sizeof(history)) && !memcmp(&old,&bridge,sizeof(bridge)));
        check(!bridge.compiled_instructions[0] && !bridge.compiled_instructions[1]);
        ivn_state_release(&before);ivn_state_release(&a);++controls;
    }
}
int main(int argc,char** argv) {
    if(argc==2 && !strcmp(argv[1],"--peer-control-repro")) {
        peer_control_positive();peer_control_controls();
        printf("AUTHORED_PEER_CONTROL_PASS positives=%u controls=%u native_cpu1=0\n",positives,controls);return 0;
    }
    check(argc==1);
    for(unsigned index=0;index<6;++index)positive(index,4,0,3,1);
    positive(1,4,1,3,2);positive(2,8,0,7,1);positive(3,2,0,0,0);
    bus_controls();reserved_copy_control();peer_control_positive();peer_control_controls();
    printf("AUTHORED_CALLER_EXCHANGE_PASS positives=%u controls=%u assertions=%u\n",positives,controls,assertions);return 0;
}
