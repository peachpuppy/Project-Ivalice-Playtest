#include "ixg6_preflight_proposal.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { RAM_SIZE=65536, GUARD_BYTES=16, EXTENTS=48 };
typedef struct Fixture {
    IvnStateCopy actual,reserved;
    IvnArmBridge bridge;
    Ixg6ProfileProposal profile;
    Ixg6OriginTargetsProposal origin;
    Ixg6ProtectionProposal protection;
    IvnContinuationPlan plan;
    IvnContinuationStep path[6];IvnContinuationSpan spans[2];
    Ixg6ProtectedExtentProposal extents[EXTENTS];
    IvnArmSite sites[7];IvnArmEdge edges[6];IvnTarget origin_records[3];
    Ixg6InputWitnessProposal witness;
    uint8_t source_observer[32],other_storage[32];
    uint8_t* owned_actual[3];uint8_t* owned_reserved[3];
    unsigned data_map;
} Fixture;
static Fixture f;
static unsigned checks,positives,rejections,dispatches,metadata_calls;
static void check_at(int yes,unsigned line){++checks;if(!yes){fprintf(stderr,"FAIL line=%u\n",line);exit(2);}}
#define CHECK(x) check_at((x),__LINE__)
static unsigned cpu0(void){++metadata_calls;return 0;}
static unsigned cpu1(void){++metadata_calls;return 1;}
static unsigned wrong_cpu(void){++metadata_calls;return 1;}
static void never_dispatch(void){++dispatches;}
static void different_dispatch(void){dispatches+=2;}
static void put(uint8_t* memory,uint32_t address,uint32_t word){for(unsigned i=0;i<4;++i)memory[address-0x1000+i]=(uint8_t)(word>>(8*i));}
static void extent(const void* p,size_t n,enum Ixg6StorageRoleProposal role) {
    CHECK(f.protection.count<EXTENTS);f.extents[f.protection.count++]=(Ixg6ProtectedExtentProposal){p,n,role};
}
static void reserve_extents(void) {
    f.protection.plan=&f.plan;f.protection.extents=f.extents;f.protection.count=0;
    extent(&f.plan,sizeof(f.plan),IXG6_PLAN_STORAGE);extent(f.path,sizeof(f.path),IXG6_PLAN_STORAGE);
    extent(f.spans,sizeof(f.spans),IXG6_PLAN_STORAGE);
    extent(&f.reserved,sizeof(f.reserved),IXG6_EXPECTED_RESERVED_STORAGE);
    extent(f.reserved.regions,f.reserved.count*sizeof(IvnRegion),IXG6_EXPECTED_RESERVED_STORAGE);
    extent(f.reserved.maps,f.reserved.map_count*sizeof(IvnMap),IXG6_EXPECTED_RESERVED_STORAGE);
    extent(f.reserved.targets,f.reserved.target_count*sizeof(IvnTarget),IXG6_EXPECTED_RESERVED_STORAGE);
    extent(f.reserved.events,f.reserved.journal_capacity*sizeof(IvnEvent),IXG6_EXPECTED_RESERVED_STORAGE);
    extent(f.reserved.allocations,f.reserved.count*3*sizeof(uint8_t*),IXG6_EXPECTED_RESERVED_STORAGE);
    extent(f.reserved.sizes,f.reserved.count*sizeof(uint32_t),IXG6_EXPECTED_RESERVED_STORAGE);
    for(unsigned i=0;i<3;++i)extent(f.reserved.allocations[i],RAM_SIZE+2*GUARD_BYTES,IXG6_EXPECTED_RESERVED_STORAGE);
    extent(f.source_observer,sizeof(f.source_observer),IXG6_WITNESS_STORAGE);
    extent(f.other_storage,sizeof(f.other_storage),IXG6_OTHER_BOUND_STORAGE);
}
static void setup(unsigned variant,unsigned split) {
    memset(&f,0,sizeof(f));memset(&f.witness,0x5a,sizeof(f.witness));
    uint8_t* bytes=malloc(RAM_SIZE),*states=malloc(RAM_SIZE),*permissions=malloc(RAM_SIZE);
    CHECK(bytes && states && permissions);memset(bytes,0xa5,RAM_SIZE);memset(states,IVN_KNOWN,RAM_SIZE);memset(permissions,3,RAM_SIZE);
    uint32_t delta=variant?0x100u:0;
    const uint32_t pcs[6]={0x1000,0x1004,0x1008,0x100c,0x2000,0x2004};
    const uint32_t words[6]={0xe1a05000,0xe1a00009,0xe1a01008,0xeb0003fb,0xe1010090,0xe12fff1e};
    const uint32_t reads[6]={1,0x200,0x100,0x2000,3,0x6000},writes[6]={0x20,1,2,0x4000,1,0};
    const uint32_t kinds[6]={IVNA_DATA,IVNA_DATA,IVNA_DATA,IVNA_CALL,IVNA_EXCHANGE,IVNA_RETURN};
    f.profile.version=1;f.profile.stop_word=0xe1a06000;f.profile.peer_pc=0x6000+delta;
    f.profile.compiled_cpu[0]=cpu0;f.profile.compiled_cpu[1]=cpu1;
    IvnTarget target[10];
    for(unsigned i=0;i<6;++i) {
        f.profile.pc[i]=pcs[i]+delta;f.profile.function[i]=never_dispatch;
        f.sites[i]=(IvnArmSite){pcs[i]+delta,words[i],reads[i],writes[i],0,kinds[i],0,never_dispatch,0};
        f.path[i]=(IvnContinuationStep){pcs[i]+delta,words[i],i==4?2u:0u,(i==3 || i==5)?1u:0u};
        f.edges[i]=(IvnArmEdge){pcs[i]+delta,i==5?0x1010+delta:pcs[i+1]+delta};
        target[i]=(IvnTarget){0,pcs[i]+delta,0,31};put(bytes,pcs[i]+delta,words[i]);
        memset(permissions+pcs[i]+delta-0x1000,IVN_R|IVN_X,4);
    }
    uint32_t stop=0x1010+delta;
    f.sites[6]=(IvnArmSite){stop,f.profile.stop_word,0,0,0,IVNA_DATA,0,NULL,0};target[6]=(IvnTarget){0,stop,0,31};
    put(bytes,stop,f.profile.stop_word);memset(permissions+stop-0x1000,5,4);
    put(bytes,f.profile.peer_pc,0x4770df03);memset(permissions+f.profile.peer_pc-0x1000,5,4);
    target[7]=(IvnTarget){1,f.profile.peer_pc,1,31};target[8]=(IvnTarget){1,f.profile.peer_pc+2,1,31};
    target[9]=(IvnTarget){0,0x6800,0,31};put(bytes,0x6800,0xe1a00000);memset(permissions+0x5800,5,4);
    f.origin_records[0]=target[9];f.origin_records[1]=target[0];f.origin_records[2]=target[7];
    f.origin=(Ixg6OriginTargetsProposal){f.origin_records,3};
    uint32_t old=variant==2?0x01000000u:0xa1b2c3d4u;put(bytes,0x9000,old);
    IvnRegion region={0x1000,RAM_SIZE,bytes,states,permissions};IvnMap maps[5];unsigned map_count=0;
    if(split) {
        maps[map_count++]=(IvnMap){0,0x1000,0x1000,0x7400,7};maps[map_count++]=(IvnMap){0,0x8400,0x8400,0xc00,7};
    } else maps[map_count++]=(IvnMap){0,0x1000,0x1000,0x8000,7};
    f.data_map=map_count;maps[map_count++]=(IvnMap){0,0x9000,0x9000,4,7};
    maps[map_count++]=(IvnMap){0,0x9004,0x9004,0x7ffc,7};maps[map_count++]=(IvnMap){1,0x1000,0x1000,0x10000,7};
    IvnWorld world={0};world.regions=&region;world.region_count=1;world.maps=maps;world.map_count=map_count;world.targets=target;world.target_count=10;
    world.now=100;world.time_limit=106;world.turn_limit=86;world.quantum[0]=world.quantum[1]=4;
    world.external_quiescent=1;world.event_limit=IVN_MAX_EVENTS;world.ipc.known=IVALICE_IPC_KNOWN_ALL;world.ipc.event_limit=999;
    for(unsigned cpu=0;cpu<2;++cpu) {
        IvaliceNativeCpuContext* c=world.cpu+cpu;c->id=cpu;c->known=cpu?0xe000:0xa301;
        c->flags_known=cpu?IVN_N:variant==0?0:variant==1?IVN_N|IVN_C:IVN_FLAGS;
        c->cpsr=cpu?0xa00000ff:0x5000009fu|(variant==1?0x40u:0u);
        for(unsigned r=0;r<16;++r)c->r[r]=0xa0000000u+r*0x101u;
        c->r[0]=0x80;c->r[8]=0x9000;c->r[9]=variant==2?0:0x11223344;c->r[13]=cpu?0xb000:0x8000;
        c->r[14]=cpu?f.profile.peer_pc+3:0xdead1235;c->r[15]=cpu?f.profile.peer_pc:f.profile.pc[0];
        c->depth=cpu?3:5;c->frame_limit=cpu?8:6;c->steps=100;c->step_limit=106;c->memory_ops=20;c->memory_limit=22;c->delay_limit=1024;
        /* Unknown raw active-bank SP is NOT the current live SP. */
        c->banks[0]=(IvnBank){0xfffffff1,0x12345678,0,0xaabbccdd,0,cpu?0xa000:0x7000,cpu?0xc000:0x8800};
        c->banks[1]=(IvnBank){cpu?0xc100:0x9100,1,1,0x11223344,0,cpu?0xc000:0x9000,cpu?0xc200:0x9200};
        c->banks[2]=(IvnBank){cpu?0xc300:0x9300,2,1,0x88776655,0,cpu?0xc200:0x9200,cpu?0xc400:0x9400};
        for(unsigned i=0;i<c->depth;++i)c->frames[i]=(IvnFrame){cpu,cpu?f.profile.peer_pc+3:stop,31,c->r[13]+16*i};
    }
    world.cpu[1].blocked=1;world.cpu[1].deadline=107;world.cpu[1].continuation=f.profile.peer_pc+2;
    world.port_delay=(IvnPortDelaySite){1,1,f.profile.peer_pc,1,31,0xdf03,1024};
    world.port_pending.active=1;world.port_pending.depth=3;world.port_pending.sp=0xb000;
    world.port_pending.lr=f.profile.peer_pc+3;world.port_pending.control=255;
    memcpy(world.port_pending.frames,world.cpu[1].frames,3*sizeof(IvnFrame));
    for(unsigned i=0;i<IVN_MAX_EVENTS;++i)world.events[i]=(IvnEvent){90,91,92,93,94,95};
    CHECK(ivn_prepare(&world)==IVN_OK);world.turns=80;
    IvnEvent* events=malloc(512*sizeof(IvnEvent));CHECK(events!=NULL);
    for(unsigned i=0;i<512;++i)events[i]=(IvnEvent){i<510?IVN_IO_READ:99,0,1,2,3,i<510?99:999};
    IvnEventJournal journal={events,512,510};CHECK(ivn_state_copy(&f.actual,&world,&journal)==IVN_OK);
    memcpy(f.actual.events,events,512*sizeof(IvnEvent));
    CHECK(ivn_state_copy(&f.reserved,&f.actual.world,&f.actual.journal)==IVN_OK);
    memcpy(f.reserved.events,f.actual.events,512*sizeof(IvnEvent));
    for(unsigned i=0;i<3;++i){f.owned_actual[i]=f.actual.allocations[i];f.owned_reserved[i]=f.reserved.allocations[i];}
    free(events);free(bytes);free(states);free(permissions);
    f.bridge.world=&f.actual.world;f.bridge.bank[0]=(IvnArmBank){0,cpu0,f.sites,7,f.edges,6};f.bridge.bank[1]=(IvnArmBank){1,cpu1,NULL,0,NULL,0};
    f.spans[0]=(IvnContinuationSpan){0x9000,4,3,1};
    f.plan=(IvnContinuationPlan){1,f.profile.pc[0],stop,f.profile.stop_word,f.path,6,f.spans,1,6,2,6,6,2,&f.reserved.world,&f.reserved.journal};
    reserve_extents();
}
typedef struct Saved {const void* pointer;size_t size;uint8_t* bytes;} Saved;
typedef struct Snapshot {Saved range[24];unsigned count;} Snapshot;
static void save(Snapshot* snapshot,const void* p,size_t n) {
    CHECK(snapshot->count<24);Saved* s=snapshot->range+snapshot->count++;s->pointer=p;s->size=n;s->bytes=malloc(n);CHECK(s->bytes!=NULL);memcpy(s->bytes,p,n);
}
static void snapshot(Snapshot* s) {
    memset(s,0,sizeof(*s));save(s,&f,sizeof(f));
    const IvnStateCopy* states[2]={&f.actual,&f.reserved};
    for(unsigned c=0;c<2;++c) {
        const IvnStateCopy* a=states[c];
        save(s,a->regions,sizeof(IvnRegion));save(s,a->maps,a->map_count*sizeof(IvnMap));save(s,a->targets,a->target_count*sizeof(IvnTarget));
        save(s,a->events,512*sizeof(IvnEvent));save(s,a->allocations,3*sizeof(uint8_t*));save(s,a->sizes,sizeof(uint32_t));
        for(unsigned i=0;i<3;++i)save(s,c?f.owned_reserved[i]:f.owned_actual[i],RAM_SIZE+2*GUARD_BYTES);
    }
}
static void preserved(Snapshot* s,int success) {
    for(unsigned i=0;i<s->count;++i) {
        Saved* r=s->range+i;
        if(i==0 && success) {
            size_t offset=offsetof(Fixture,witness);memcpy(r->bytes+offset,&f.witness,sizeof(f.witness));
        }
        CHECK(!memcmp(r->bytes,r->pointer,r->size));free(r->bytes);
    }
}
static IvnResult call_guard(const Ixg6ProfileProposal* profile,const IvnArmBridge* bridge,
    const Ixg6OriginTargetsProposal* origin,const Ixg6ProtectionProposal* protection,Ixg6InputWitnessProposal* witness,int success) {
    Snapshot s;snapshot(&s);IvnResult z=ixg6_preflight_capture_proposed(&f.actual,bridge,profile,origin,protection,witness);
    preserved(&s,success);CHECK(!dispatches);CHECK(!f.bridge.compiled_instructions[0] && !f.bridge.compiled_instructions[1]);return z;
}
static void cleanup(void) {
    for(unsigned i=0;i<3;++i) {
        f.actual.allocations[i]=f.owned_actual[i];f.reserved.allocations[i]=f.owned_reserved[i];
        uint8_t** actual=i==0?&f.actual.regions[0].bytes:i==1?&f.actual.regions[0].state:&f.actual.regions[0].permissions;
        uint8_t** expected=i==0?&f.reserved.regions[0].bytes:i==1?&f.reserved.regions[0].state:&f.reserved.regions[0].permissions;
        *actual=f.owned_actual[i]+GUARD_BYTES;*expected=f.owned_reserved[i]+GUARD_BYTES;
    }
    ivn_state_release(&f.actual);ivn_state_release(&f.reserved);
}
static void positive_cases(void) {
    for(unsigned i=0;i<3;++i) {
        setup(i,i==1);
        CHECK(f.actual.maps[0].permissions==7 && f.actual.maps[f.data_map].permissions==7);
        CHECK(f.actual.regions[0].permissions[f.profile.pc[0]-0x1000]==5 && f.actual.regions[0].permissions[0x8000]==3);
        CHECK(call_guard(&f.profile,&f.bridge,&f.origin,&f.protection,&f.witness,1)==IVN_OK);
        CHECK(f.witness.address==0x9000 && f.witness.physical_address==0x9000 && f.witness.old_word==(i==2?0x01000000u:0xa1b2c3d4u));
        CHECK(f.witness.replacement==(i==2?0u:0x11223344u) && f.witness.saved_irq==0x80);cleanup();++positives;
    }
    setup(0,0);
    for(unsigned cpu=0;cpu<2;++cpu)f.actual.world.cpu[cpu].banks[2]=(IvnBank){0xdeadbeef,0x12345679,0,0xfedcba98,0,0,4};
    f.plan.max_steps=f.plan.max_ticks=f.plan.max_turns=64;f.plan.max_data=32;f.plan.max_events=8;
    CHECK(call_guard(&f.profile,&f.bridge,&f.origin,&f.protection,&f.witness,1)==IVN_OK);cleanup();++positives;
    setup(0,0); /* Empty live suffix at a known inactive SP is allowed. */
    f.actual.world.cpu[0].banks[1].sp=f.actual.world.cpu[0].banks[1].high;
    CHECK(call_guard(&f.profile,&f.bridge,&f.origin,&f.protection,&f.witness,1)==IVN_OK);cleanup();++positives;
}
static void rejection_cases(void) {
    for(unsigned fault=0;fault<68;++fault) {
        setup(0,0);IvnWorld* w=&f.actual.world;
        const Ixg6ProfileProposal* profile=&f.profile;const IvnArmBridge* bridge=&f.bridge;
        const Ixg6OriginTargetsProposal* origin=&f.origin;const Ixg6ProtectionProposal* protection=&f.protection;
        Ixg6InputWitnessProposal* witness=&f.witness;
        switch(fault) {
        case 0:w->cpu[0].known&=~1u;break;case 1:w->cpu[0].known&=~0x100u;break;
        case 2:w->cpu[0].known&=~0x200u;break;case 3:w->cpu[0].known&=~0x2000u;break;
        case 4:w->cpu[0].known&=~0x8000u;break;case 5:w->cpu[0].r[8]|=1;break;
        case 6:w->cpu[0].r[8]=0x04000000;break;case 7:w->cpu[0].r[8]=0xfffffffc;break;
        case 8:f.actual.regions[0].state[0x8003]=IVN_UNKNOWN;break;case 9:f.actual.regions[0].state[0x8000]=255;break;
        case 10:f.actual.regions[0].permissions[0x8002]=IVN_R;break;case 11:f.actual.regions[0].permissions[0x8002]=7;break;
        case 12:w->cpu[0].cpsr|=32;break;case 13:w->cpu[0].cpsr&=~128u;break;
        case 14:--w->cpu[0].step_limit;break;case 15:--w->cpu[0].memory_limit;break;
        case 16:--w->time_limit;break;case 17:--w->turn_limit;break;
        case 18:w->cpu[0].frame_limit=5;break;case 19:w->cpu[1].deadline=w->now+6;break;
        case 20:f.actual.journal.count=511;f.actual.events[510]=f.actual.events[509];break;
        case 21:w->port_pending.frames[0].tag^=4;break;case 22:w->cpu[1].blocked=0;break;
        case 23:f.sites[4].word|=1u<<22;break;case 24:f.sites[4].word=0xe1012090;break;
        case 25:f.sites[4].word=0xe1010092;break;case 26:f.sites[4].reads=2;break;
        case 27:f.sites[4].writes=2;break;case 28:f.sites[4].flags_required=IVN_C;break;
        case 29:f.sites[4].kind=IVNA_DATA;break;case 30:f.sites[4].fn=different_dispatch;break;
        case 31:f.edges[5].to+=4;break;case 32:f.sites[6].fn=never_dispatch;break;
        case 33:f.actual.targets[6].pc+=4;break;case 34:f.origin.count=0;break;
        case 35:f.origin_records[1]=f.origin_records[0];break;case 36:f.profile.compiled_cpu[0]=wrong_cpu;break;
        case 37:f.bridge.bank[1].site_count=1;break;case 38:f.profile.pc[1]+=4;break;
        case 39:f.path[4].data_ops=1;break;case 40:f.path[5].events=0;break;
        case 41:f.plan.max_data=1;break;case 42:f.plan.max_events=1;break;
        case 43:f.spans[0].require_known=0;break;case 44:f.plan.after=&f.actual.world;break;
        case 45:f.extents[3].role=IXG6_OTHER_BOUND_STORAGE;break;
        case 46:extent(f.actual.regions[0].bytes+0x8000,4,IXG6_WITNESS_STORAGE);break;
        case 47:witness=(Ixg6InputWitnessProposal*)(void*)(f.actual.regions[0].bytes+0x8000);break;
        case 48:memcpy(f.actual.regions[0].bytes+0x8000,&f.profile,sizeof(f.profile));profile=(const Ixg6ProfileProposal*)(const void*)(f.actual.regions[0].bytes+0x8000);break;
        case 49:f.protection.plan=(const IvnContinuationPlan*)(const void*)(f.actual.regions[0].bytes+0x8000);break;
        case 50:f.origin.targets=f.actual.targets;f.origin.count=f.actual.target_count;break;
        case 51:f.actual.maps[f.data_map].physical=0x8000;break; /* Distinct guest A aliases CPU0 live stack. */
        case 52:f.actual.maps[f.data_map].physical=0xb000;break; /* CPU1 live stack. */
        case 53:f.actual.maps[f.data_map].physical=0x1010;break; /* Future stop physical alias,not guest equality. */
        case 54:f.actual.maps[f.data_map].physical=0x2004;break; /* Future return instruction. */
        case 55:f.actual.maps[0].size=0x7004;break; /* Active-stack coverage gap after first word. */
        case 56:w->cpu[0].banks[1].known=0;break; /* Available inactive bank with unknown SP. */
        case 57:w->cpu[0].banks[1]=(IvnBank){0xdeadbeef,1,0,0,1,0,4};break; /* Not exact unavailable placeholder. */
        case 58:f.actual.allocations[0]=f.owned_reserved[0];f.actual.regions[0].bytes=f.reserved.regions[0].bytes;break;
        case 59:f.actual.allocations[0]=f.owned_actual[1];f.actual.regions[0].bytes=f.actual.regions[0].state;break;
        case 60:extent(&f.witness,sizeof(f.witness),IXG6_OTHER_BOUND_STORAGE);break;
        case 61:f.actual.regions[0].state[f.profile.pc[5]-0x1000]=IVN_UNKNOWN;break;
        case 62:case 63:case 64:case 65:case 66:case 67: {
            uint32_t address=fault==62?f.profile.pc[0]:fault==63?f.profile.pc[4]:fault==64?f.profile.pc[5]:
                fault==65?f.profile.pc[3]+4:fault==66?f.profile.peer_pc:0x6800u;
            /* Keep reservedH identical: reject before bridge sealing could removeW. */
            f.actual.regions[0].permissions[address-0x1000]=7;
            f.reserved.regions[0].permissions[address-0x1000]=7;
            break;
        }
        }
        IvnResult result=call_guard(profile,bridge,origin,protection,witness,0);
        if(result==IVN_OK)fprintf(stderr,"UNREJECTED control=%u\n",fault);
        if(fault>=62)CHECK(result==IVN_MEMORY);
        CHECK(result!=IVN_OK);cleanup();++rejections;
    }
}
int main(void) {
    CHECK(ixg6_preflight_capture_proposed(NULL,NULL,NULL,NULL,NULL,NULL)==IVN_INVALID);
    positive_cases();rejection_cases();
    printf("PASS %u assertions,%u positive guard cases,%u rejection controls; site dispatches=%u,CPU metadata calls=%u\n",checks,positives,rejections,dispatches,metadata_calls);
    return 0;
}
