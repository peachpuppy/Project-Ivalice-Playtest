/* Only synthetic translated instructions execute in this test. */
#include "ivalice_native_status_return.h"
#include "status_return_origin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "status_return_oracle.inc"
#define SIZE 65536u
static unsigned assertions,positives,controls;
static void check_at(int yes,unsigned line){++assertions;if(!yes){fprintf(stderr,"STATUS_RETURN_MISMATCH line=%u\n",line);exit(2);}}
#define check(x) check_at((x),__LINE__)
#define ok(x) check((x)==IVN_OK)
extern const IvnStatusReturnPackage authored_status_return_package;
static uint8_t bytes[SIZE],states[SIZE],permissions[SIZE];
static IvnRegion region;static IvnMap maps[6];static IvnTarget targets[STATUS_RETURN_ORIGIN_COUNT];
static const IvnTarget status_origin[]={
#include "status_return_origin.inc"
};
static IvnEvent history[512];static IvnArmBridge bridge;
static void reject(const char* why){fprintf(stderr,"UNEXPECTED_STATUS_RETURN_REJECT %s\n",why);exit(86);}
static void setup_split(IvnStateCopy* a,uint32_t cpsr,unsigned q,unsigned first,unsigned remaining,unsigned split) {
    IvnWorld w={0};memset(&bridge,0,sizeof(bridge));memset(bytes,0xa5,sizeof(bytes));
    memset(states,IVN_KNOWN,sizeof(states));memset(permissions,IVN_R|IVN_W,sizeof(permissions));
    FILE* input=fopen(STATUS_RETURN_IMAGE,"rb");check(input!=NULL);
    check(fread(bytes,1,0x5004,input)==0x5004 && fgetc(input)==EOF);fclose(input);
    region=(IvnRegion){0x1000,SIZE,bytes,states,permissions};
    maps[0]=(IvnMap){0,0x1000,0x1000,0x7000,7};
    maps[1]=(IvnMap){0,0x8000,0x8000,split?0x800:0x9000,7};
    unsigned tail=2;
    if(split)maps[tail++]=(IvnMap){0,0x8800,0x8800,0x8800,7};
    maps[tail++]=(IvnMap){0,0x101000,0x1000,SIZE,7};
    maps[tail++]=(IvnMap){1,0x1000,0x1000,0x9000,7};
    maps[tail++]=(IvnMap){1,0xa000,0xa000,0x7000,7};
    w.regions=&region;w.region_count=1;w.maps=maps;w.map_count=tail;w.targets=targets;w.target_count=29;
    const IvnStatusReturnPackage* p=&authored_status_return_package;
    memcpy(targets,status_origin,sizeof(status_origin));
    w.target_count=STATUS_RETURN_ORIGIN_COUNT;
    for(unsigned i=0;i<STATUS_RETURN_ORIGIN_COUNT;++i) {
        unsigned n=targets[i].thumb?2:4;
        for(unsigned j=0;j<n;++j)permissions[targets[i].pc-0x1000+j]=IVN_R|IVN_X;
    }
    for(unsigned j=0;j<4;++j){permissions[0x18+j]=IVN_R;permissions[0x100c+j]=IVN_R;}
    w.now=100;w.time_limit=1000;w.turn_limit=1000;w.quantum[0]=w.quantum[1]=q;
    w.next_cpu=first;w.remaining=remaining;w.external_quiescent=1;w.event_limit=IVN_MAX_EVENTS;
    w.ipc.known=IVALICE_IPC_KNOWN_ALL;w.ipc.event_limit=999;
    for(unsigned cpu=0;cpu<2;++cpu) {
        IvaliceNativeCpuContext* c=w.cpu+cpu;c->id=cpu;c->known=0xffff;c->flags_known=IVN_FLAGS;
        c->cpsr=cpu?0xff:cpsr;for(unsigned j=0;j<16;++j)c->r[j]=0xa0000000+j*0x101+cpu*0x10000;
        c->r[13]=cpu?0xb000:0x8000;c->r[14]=cpu?0x6003:0xdead0100;c->r[15]=cpu?0x6000:0x1000;
        c->depth=3;c->frame_limit=8;c->steps=20+cpu;c->step_limit=c->steps+25;c->memory_ops=7+cpu;c->memory_limit=c->memory_ops+16;
        c->delay_used=3+cpu;c->delay_limit=1024;c->banks[0]=(IvnBank){c->r[13],c->r[14],3,0x87654321,0,cpu?0xa000:0x7000,cpu?0xc000:0x9000};
        c->banks[1]=(IvnBank){cpu?0xc100:0x9100,0x88776655,0,0xfedcba98,0,cpu?0xc000:0x9000,cpu?0xc100:0x9100};
        c->banks[2]=(IvnBank){cpu?0xc300:0x9300,0x12345678,0,0x98765432,0,cpu?0xc200:0x9200,cpu?0xc300:0x9300};
        for(unsigned f=0;f<3;++f)c->frames[f]=(IvnFrame){cpu,cpu?0x6003:0x1010,31,c->r[13]+16*f};
        c->frames[7]=(IvnFrame){71,72,73,74};
    }
    w.cpu[1].known&=~(1u<<11);w.cpu[1].flags_known=IVN_N;w.cpu[1].blocked=1;w.cpu[1].deadline=1000;w.cpu[1].continuation=0x6002;
    w.port_delay=(IvnPortDelaySite){1,1,0x6000,1,31,0xdf03,1024};
    w.port_pending.active=1;w.port_pending.depth=3;w.port_pending.sp=0xb000;w.port_pending.lr=0x6003;w.port_pending.control=255;
    memcpy(w.port_pending.frames,w.cpu[1].frames,3*sizeof(IvnFrame));w.port_pending.frames[7]=(IvnFrame){81,82,83,84};
    for(unsigned i=0;i<IVN_MAX_EVENTS;++i)w.events[i]=(IvnEvent){91,92,93,94+i,95,96};
    for(unsigned i=0;i<512;++i)history[i]=(IvnEvent){i<3?IVN_IO_READ:101,i<3?0:102,103,104+i,105,i<3?99:UINT64_C(0xfedcba9876543210)};
    states[0x7500]=IVN_UNKNOWN;states[0x7501]=IVN_OPAQUE;
    ok(ivn_prepare(&w));w.turns=80;w.next_cpu=first;w.remaining=remaining;
    IvnEventJournal j={history,512,3};ok(ivn_state_copy(a,&w,&j));memcpy(a->events,history,sizeof(history));
    bridge.world=&a->world;bridge.reject=reject;bridge.bank[0]=p->bank[0];bridge.bank[1]=p->bank[1];
}
static void setup(IvnStateCopy* a,uint32_t cpsr,unsigned q,unsigned first,unsigned remaining) {
    setup_split(a,cpsr,q,first,remaining,0);
}
static void scalar_oracle(const IvnStateCopy* a,unsigned index) {
    const IvaliceNativeCpuContext* c=a->world.cpu;
    check(c->cpsr==oracle_cases[index][1]);check(c->known==0xffff && c->flags_known==IVN_FLAGS);
    for(unsigned r=0;r<16;++r)check(c->r[r]==(r==1?oracle_cases[index][1]:oracle_registers[r]));
    check(!memcmp(a->regions[0].bytes+0x6fc8,oracle_stack,56));
    check(c->depth==5 && c->frames[5].tag==0x4104 && c->frames[5].sp==0x7fc8);
    check(c->frames[4].sp==0x7fe8 && c->r[13]!=c->frames[4].sp);
    const IvnEvent* e=a->events+a->journal.count-1;
    check(a->journal.count==8 && e->kind==IVN_RETURNED && e->pc==0x5010 && e->a==0x4104 && e->b==6 && e->time==124);
    check(a->world.now==125 && a->world.turns==105 && c->steps==45 && c->memory_ops==23);
}
static void positive(unsigned index,unsigned q,unsigned first,unsigned split,unsigned tag,unsigned literal_permissions,unsigned unavailable_banks) {
    IvnStateCopy a={0},expected={0};setup_split(&a,oracle_cases[index][0],q,first,0,split);
    memset(a.regions[0].state+0x6fc8,(int)tag,56);
    for(unsigned j=0;j<4;++j) {
        a.regions[0].permissions[0x18+j]=(uint8_t)literal_permissions;
        a.regions[0].permissions[0x100c+j]=(uint8_t)literal_permissions;
    }
    if(unavailable_banks)for(unsigned cpu=0;cpu<2;++cpu)for(unsigned bank=1;bank<3;++bank) {
        a.world.cpu[cpu].banks[bank].low=0;a.world.cpu[cpu].banks[bank].high=4;
        a.world.cpu[cpu].banks[bank].known=a.world.cpu[cpu].banks[bank].spsr_known=0;
    }
    ok(ivn_status_return_admit(&a,&bridge,&authored_status_return_package));
    ok(ivn_status_return_expected(&a,&expected,&authored_status_return_package));scalar_oracle(&expected,index);
    check(ivn_status_return_run(&a,&bridge,&authored_status_return_package)==IVN_DONE);scalar_oracle(&a,index);
    check(bridge.compiled_instructions[0]==25 && !bridge.compiled_instructions[1]);
    ok(ivn_state_equal(&a.world,&a.journal,&expected.world,&expected.journal));
    ok(ivn_state_guards(&a));ivn_state_release(&expected);ivn_state_release(&a);++positives;
}
static void admission_controls(void) {
    for(unsigned fault=0;fault<13;++fault) {
        IvnStateCopy a={0},before={0};setup(&a,0x300000df,4,1,0);
        if(fault==0)a.targets[0].pc^=4;
        if(fault==1)a.regions[0].bytes[0x400c]^=1;
        if(fault==2)a.regions[0].bytes[0x3104]^=1;
        if(fault==3)a.world.cpu[1].deadline=a.world.now+25;
        if(fault==4)a.regions[0].state[0x6fc8]=255;
        if(fault==5)a.maps[1].physical=0x7fc8;
        if(fault==6)--a.world.cpu[0].step_limit;
        if(fault==7)a.world.cpu[0].frame_limit=5;
        if(fault==8)a.regions[0].permissions[0x18]=IVN_W;
        if(fault==9)a.regions[0].permissions[0x18]=IVN_R|IVN_X;
        if(fault>=10) {
            IvnBank* bank=&a.world.cpu[0].banks[1];bank->low=0;bank->high=fault==11?8:4;
            bank->known=0;bank->spsr_known=fault==10?1u:0;
            if(fault==12){bank->low=4;bank->high=8;}
        }
        ok(ivn_state_copy(&before,&a.world,&a.journal));memcpy(before.events,a.events,sizeof(history));
        IvnArmBridge old=bridge;
        check(ivn_status_return_admit(&a,&bridge,&authored_status_return_package)!=IVN_OK);
        ok(ivn_state_equal(&a.world,&a.journal,&before.world,&before.journal));
        check(!memcmp(a.events,before.events,sizeof(history)) && !memcmp(&old,&bridge,sizeof(bridge)));
        check(!bridge.compiled_instructions[0] && !bridge.compiled_instructions[1]);
        ivn_state_release(&before);ivn_state_release(&a);++controls;
    }
}
int main(void) {
    for(unsigned index=0;index<32;++index)for(unsigned first=0;first<2;++first)
        for(unsigned q=1;q<=4;q*=2)positive(index,q,first,0,IVN_KNOWN,IVN_R,0);
    positive(7,4,1,1,IVN_KNOWN,IVN_R,0);
    positive(7,4,1,0,IVN_KNOWN,IVN_R|IVN_W,0);
    positive(7,2,1,0,IVN_KNOWN,IVN_R|IVN_W,1);
    for(unsigned tag=IVN_UNKNOWN;tag<=IVN_SCRATCH;++tag)positive(7,2,0,0,tag,IVN_R,0);
    admission_controls();
    printf("AUTHORED_STATUS_RETURN_PASS positives=%u controls=%u assertions=%u\n",positives,controls,assertions);return 0;
}
