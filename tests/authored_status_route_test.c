/* Executes only independently authored translated instructions. */
#include "status_route_contract.h"
#include "status_route_emission.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "status_route_oracle.inc"
#define SIZE 65536u
static unsigned assertions,positives,controls;
static void check_at(int yes,unsigned line){++assertions;if(!yes){fprintf(stderr,"STATUS_ROUTE_MISMATCH line=%u\n",line);exit(2);}}
#define check(x) check_at((x),__LINE__)
#define ok(x) check((x)==IVN_OK)
unsigned authored_cpu0_static(void);unsigned authored_cpu1_static(void);
static uint8_t bytes[SIZE],states[SIZE],permissions[SIZE];
static IvnRegion region;static IvnMap maps[6];static IvnTarget targets[29];
static IvnArmSite sites[27];static IvnArmEdge edges[23];static IvnEvent history[512];
static IvnArmBridge bridge;
static void reject(const char* why){fprintf(stderr,"UNEXPECTED_STATUS_NATIVE_REJECT %s\n",why);exit(86);}
static void setup_split(IvnStateCopy* a,uint32_t cpsr,unsigned q,unsigned first,unsigned remaining,unsigned split) {
    IvnWorld w={0};memset(&bridge,0,sizeof(bridge));memset(bytes,0xa5,sizeof(bytes));
    memset(states,IVN_KNOWN,sizeof(states));memset(permissions,IVN_R|IVN_W,sizeof(permissions));
    FILE* input=fopen(STATUS_ROUTE_IMAGE,"rb");check(input!=NULL);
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
    for(unsigned i=0;i<23;++i) {
        const StatusRouteRecord* r=status_route_records+i;
        sites[i]=(IvnArmSite){r->pc,r->word,r->reads,r->writes,r->flags,r->kind,r->registers,status_route_function(r->owner),0};
        edges[i]=(IvnArmEdge){r->pc,status_route_next[i]};targets[i]=(IvnTarget){0,r->pc,0,31};
        for(unsigned j=0;j<4;++j)permissions[r->pc-0x1000+j]=IVN_R|IVN_X;
    }
    const uint32_t stop[4]={0x1010,0x3018,0x4104,0x500c};
    for(unsigned i=0;i<4;++i) {
        sites[23+i]=(IvnArmSite){stop[i],0xe1a00000,0,0,0,IVNA_DATA,0,NULL,0};
        targets[23+i]=(IvnTarget){0,stop[i],0,31};
        for(unsigned j=0;j<4;++j)permissions[stop[i]-0x1000+j]=IVN_R|IVN_X;
    }
    for(unsigned j=0;j<4;++j){permissions[0x18+j]=IVN_R;permissions[0x100c+j]=IVN_R;permissions[0x5000+j]=IVN_R|IVN_X;}
    targets[27]=(IvnTarget){1,0x6000,1,31};targets[28]=(IvnTarget){1,0x6002,1,31};
    w.now=100;w.time_limit=1000;w.turn_limit=1000;w.quantum[0]=w.quantum[1]=q;
    w.next_cpu=first;w.remaining=remaining;w.external_quiescent=1;w.event_limit=IVN_MAX_EVENTS;
    w.ipc.known=IVALICE_IPC_KNOWN_ALL;w.ipc.event_limit=999;
    for(unsigned cpu=0;cpu<2;++cpu) {
        IvaliceNativeCpuContext* c=w.cpu+cpu;c->id=cpu;c->known=0xffff;c->flags_known=IVN_FLAGS;
        c->cpsr=cpu?0xff:cpsr;for(unsigned j=0;j<16;++j)c->r[j]=0xa0000000+j*0x101+cpu*0x10000;
        c->r[13]=cpu?0xb000:0x8000;c->r[14]=cpu?0x6003:0xdead0100;c->r[15]=cpu?0x6000:0x1000;
        c->depth=3;c->frame_limit=8;c->steps=20+cpu;c->step_limit=c->steps+23;c->memory_ops=7+cpu;c->memory_limit=c->memory_ops+16;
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
    bridge.world=&a->world;bridge.reject=reject;bridge.bank[0]=(IvnArmBank){0,authored_cpu0_static,sites,27,edges,23};
    bridge.bank[1]=(IvnArmBank){1,authored_cpu1_static,NULL,0,NULL,0};
}
static void setup(IvnStateCopy* a,uint32_t cpsr,unsigned q,unsigned first,unsigned remaining) {
    setup_split(a,cpsr,q,first,remaining,0);
}
static void independent_oracle(const IvnStateCopy* e,unsigned index) {
    const IvaliceNativeCpuContext* c=e->world.cpu;check(c->cpsr==oracle_cases[index][1]);
    for(unsigned r=0;r<16;++r)check(c->r[r]==(r<2?oracle_cases[index][1]:oracle_registers[r]));
    check(!memcmp(e->regions[0].bytes+0x6fc8,oracle_stack,56));
}
static void reject_unchanged(IvnStateCopy* a,uint32_t mask) {
    IvnStateCopy before={0};ok(ivn_state_copy(&before,&a->world,&a->journal));memcpy(before.events,a->events,sizeof(history));
    IvnArmBridge old=bridge;check(status_route_preflight(a,&bridge,mask)!=IVN_OK);
    ok(ivn_state_equal(&a->world,&a->journal,&before.world,&before.journal));
    check(!memcmp(a->events,before.events,sizeof(history)) && !memcmp(&old,&bridge,sizeof(bridge)));
    check(!bridge.compiled_instructions[0] && !bridge.compiled_instructions[1]);
    ok(ivn_state_guards(a));ivn_state_release(&before);++controls;
}
static void negatives(void) {
    for(unsigned fault=0;fault<27;++fault) {
        IvnStateCopy a={0};setup(&a,0x300000df,4,1,0);IvnWorld* w=&a.world;uint32_t mask=255;
        switch(fault) {
        case 0:w->cpu[0].flags_known=IVN_N|IVN_Z;break;
        case 1:w->cpu[0].flags_known=IVN_FLAGS&~IVN_C;break;
        case 2:w->cpu[0].flags_known=IVN_FLAGS&~IVN_V;break;
        case 3:w->cpu[0].cpsr=(w->cpu[0].cpsr&~31u)|18;w->cpu[0].banks[1].low=0x7000;w->cpu[0].banks[1].high=0x9000;break;
        case 4:w->cpu[0].cpsr|=32;break;
        case 5:mask=1;break;
        case 6:mask=0xffffffff;break;
        case 7:sites[22].kind=IVNA_DATA;break;
        case 8:sites[20].flags_required=IVN_N|IVN_Z;break;
        case 9:sites[21].word|=1u<<20;break;
        case 10:sites[22].word|=8u<<16;break;
        case 11:sites[5].word=0xe1a0300a;break; /* Lost selector-producing source. */
        case 12:--w->cpu[0].step_limit;break;
        case 13:--w->cpu[0].memory_limit;break;
        case 14:w->time_limit=w->now+22;break;
        case 15:w->turn_limit=w->turns+22;break;
        case 16:w->cpu[1].deadline=w->now+23;break;
        case 17:w->cpu[0].frame_limit=5;break;
        case 18:w->cpu[0].banks[0].low=0x7fcc;break;
        case 19:a.regions[0].permissions[0x6fc8]=IVN_R;break;
        case 20:a.regions[0].state[0x18]=IVN_UNKNOWN;break;
        case 21:a.maps[4].physical=0x7fc8;break; /* Valid RW alias of peer stack, code unchanged. */
        case 22:w->port_pending.frames[0].tag^=4;break;
        case 23:a.journal.count=509;for(unsigned i=3;i<509;++i)a.events[i]=a.events[2];break;
        case 24:w->cpu[0].cpsr&=~128u;break;
        case 25:edges[18].to=0x4018;break;
        case 26:a.regions[0].state[0x5002]=IVN_UNKNOWN;break;
        }
        reject_unchanged(&a,mask);ivn_state_release(&a);
    }
}
static IvnResult native_step(IvnWorld* w,unsigned cpu,void* arg){(void)w;return ivn_arm_step(arg,cpu);}
static void consumed_input_cutpoint(uint32_t pc,uint32_t lost_registers,uint32_t lost_flags) {
    IvnStateCopy a={0};setup(&a,0x300000df,1,0,0);ok(status_route_preflight(&a,&bridge,255));
    const IvnNativeStep callbacks[2]={native_step,native_step};
    check(ivn_run_counted_to_stop(&a.world,callbacks,&bridge,0,pc)==IVN_DONE);
    a.world.cpu[0].known&=~lost_registers;a.world.cpu[0].flags_known&=~lost_flags;
    IvnStateCopy before={0};ok(ivn_state_copy(&before,&a.world,&a.journal));
    memcpy(before.events,a.events,sizeof(history));
    uint64_t compiled=bridge.compiled_instructions[0];check(ivn_arm_step(&bridge,0)==IVN_UNKNOWN_VALUE);
    ok(ivn_state_equal(&a.world,&a.journal,&before.world,&before.journal));check(bridge.compiled_instructions[0]==compiled);
    check(!memcmp(a.events,before.events,sizeof(history)) && !memcmp(a.world.events,before.world.events,sizeof(a.world.events)));
    ivn_state_release(&before);ivn_state_release(&a);++controls;
}
static void repaired_boundaries(void) {
    for(unsigned fault=0;fault<4;++fault) {
        IvnStateCopy a={0};setup(&a,0x300000df,4,0,0);
        if(fault==0) {
            /* Reviewer map: [1000,8000)->identity, [8000,11000)->7fc8.
             * New save bytes alias the beginning of the older live stack. */
            a.maps[1].physical=0x7fc8;
        } else if(fault==1)a.regions[0].state[0x6fe8]=255;
        else if(fault==2)a.regions[0].state[0x6fff]=255;
        else a.maps[1].guest=0x8004; /* Unmapped older-stack prefix. */
        ok(ivn_validate(&a.world));
        IvnResult expected=fault==1 || fault==2?IVN_INVALID:IVN_MEMORY;
        check(status_route_preflight(&a,&bridge,255)==expected);
        reject_unchanged(&a,255);ivn_state_release(&a);
    }
    /* All valid byte-state tags may be overwritten without reading old bytes. */
    for(unsigned tag=IVN_UNKNOWN;tag<=IVN_SCRATCH;++tag) {
        IvnStateCopy a={0},expected={0};setup(&a,0x300000df,4,1,0);
        memset(a.regions[0].state+0x6fc8,(int)tag,56);
        ok(status_route_preflight(&a,&bridge,255));ok(status_route_expected(&a,&expected));
        independent_oracle(&expected,7);
        check(status_route_run(&a,&bridge,&expected,255)==IVN_DONE);
        independent_oracle(&a,7);ok(ivn_state_guards(&a));ok(ivn_state_guards(&expected));
        ivn_state_release(&expected);ivn_state_release(&a);++positives;
    }
    /* Older live suffix has two contiguous map segments, physically adjacent
     * to the new-save end. Valid splits/adjacency must not be overrejected. */
    IvnStateCopy a={0},expected={0};setup_split(&a,0x300000df,4,1,0,1);
    ok(status_route_preflight(&a,&bridge,255));ok(status_route_expected(&a,&expected));
    independent_oracle(&expected,7);
    check(status_route_run(&a,&bridge,&expected,255)==IVN_DONE);
    independent_oracle(&a,7);ok(ivn_state_guards(&a));ok(ivn_state_guards(&expected));
    ivn_state_release(&expected);ivn_state_release(&a);++positives;
}
int main(void) {
    for(unsigned i=0;i<32;++i)for(unsigned first=0;first<2;++first) {
        IvnStateCopy a={0},expected={0};unsigned q=first?4:1;setup(&a,oracle_cases[i][0],q,first,0);
        ok(status_route_preflight(&a,&bridge,STATUS_ROUTE_EFFECTIVE_MASK));ok(status_route_expected(&a,&expected));independent_oracle(&expected,i);
        IvnResult result=status_route_run(&a,&bridge,&expected,STATUS_ROUTE_EFFECTIVE_MASK);
        if(result!=IVN_DONE)fprintf(stderr,"STATUS_CASE id=%u first=%u result=%s retired=%llu pc=%x mem=%llu now=%llu next=%u remaining=%u expected=%u/%u\n",
            i,first,ivn_result_name(result),(unsigned long long)bridge.compiled_instructions[0],a.world.cpu[0].r[15],
            (unsigned long long)a.world.cpu[0].memory_ops,(unsigned long long)a.world.now,a.world.next_cpu,a.world.remaining,
            expected.world.next_cpu,expected.world.remaining);
        if(result!=IVN_DONE) {
            const IvaliceNativeCpuContext* x=a.world.cpu;const IvaliceNativeCpuContext* y=expected.world.cpu;
            for(unsigned r=0;r<16;++r)if(x->r[r]!=y->r[r])fprintf(stderr,"REG r%u %x expected %x\n",r,x->r[r],y->r[r]);
            fprintf(stderr,"CPU equal=%d peer=%d cpsr=%x/%x flags=%x/%x known=%x/%x depth=%u/%u journal=%zu/%zu worldequal=%s\n",
                ivn_cpu_state_equal(x,y),ivn_cpu_state_equal(x+1,y+1),x->cpsr,y->cpsr,x->flags_known,y->flags_known,x->known,y->known,x->depth,y->depth,
                a.journal.count,expected.journal.count,ivn_result_name(ivn_state_equal(&a.world,&a.journal,&expected.world,&expected.journal)));
            for(unsigned n=0;n<SIZE;++n)if(a.regions[0].bytes[n]!=expected.regions[0].bytes[n] || a.regions[0].state[n]!=expected.regions[0].state[n] || a.regions[0].permissions[n]!=expected.regions[0].permissions[n]) {
                fprintf(stderr,"MEM first=%x bytes=%x/%x state=%x/%x perm=%x/%x\n",n,a.regions[0].bytes[n],expected.regions[0].bytes[n],a.regions[0].state[n],expected.regions[0].state[n],a.regions[0].permissions[n],expected.regions[0].permissions[n]);break;
            }
        }
        check(result==IVN_DONE);
        check(bridge.compiled_instructions[0]==23 && !bridge.compiled_instructions[1]);
        independent_oracle(&a,i);ok(ivn_state_guards(&a));ok(ivn_state_guards(&expected));
        ivn_state_release(&expected);ivn_state_release(&a);++positives;
    }
    /* Overwritten entry inputs are not required selector inputs. */
    IvnStateCopy a={0},expected={0};setup(&a,0x300000df,4,0,2);a.world.cpu[0].known&=~(15u|(1u<<10)|(1u<<11)|(1u<<12));
    ok(status_route_preflight(&a,&bridge,255));ok(status_route_expected(&a,&expected));
    check(status_route_run(&a,&bridge,&expected,255)==IVN_DONE);ivn_state_release(&expected);ivn_state_release(&a);++positives;
    /* Exact stack/frame/time/turn/lifetime-journal lower bounds must succeed. */
    memset(&a,0,sizeof(a));memset(&expected,0,sizeof(expected));setup(&a,0x300000df,4,1,2);
    a.world.cpu[0].banks[0].low=0x7fc8;a.world.cpu[0].frame_limit=6;
    a.world.time_limit=a.world.now+23;a.world.turn_limit=a.world.turns+23;
    for(unsigned i=3;i<508;++i)a.events[i]=a.events[2];a.journal.count=508;
    ok(status_route_preflight(&a,&bridge,255));ok(status_route_expected(&a,&expected));
    check(status_route_run(&a,&bridge,&expected,255)==IVN_DONE);ivn_state_release(&expected);ivn_state_release(&a);++positives;
    /* Expected storage alias is rejected before compiled dispatch. */
    memset(&a,0,sizeof(a));setup(&a,0x300000df,1,0,0);
    check(status_route_run(&a,&bridge,&a,255)==IVN_INVALID && !bridge.compiled_instructions[0]);
    ivn_state_release(&a);++controls;
    negatives();consumed_input_cutpoint(0x4010,8,0);
    consumed_input_cutpoint(0x5000,0,IVN_C);consumed_input_cutpoint(0x5000,0,IVN_V);
    repaired_boundaries();
    printf("AUTHORED_STATUS_ROUTE_PASS cases=%u controls=%u assertions=%u original_execution=0\n",positives,controls,assertions);return 0;
}
