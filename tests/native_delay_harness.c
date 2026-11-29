/* Original region only in private banks. Never loads expected CPU/memory as
 * continuation state: each schedule forks the ACTUAL checked native checkpoint. */
#define IVN_DELAY_EXTENSION 1
#include "native_sync_harness.c"
#include "ivalice_native_schedule.h"
static const IvnDelaySchedule* active_schedule;
static IvnWorld origin;static IvnArmBridge origin_bridge;
static uint8_t *saved_bytes[8],*saved_state[8],*saved_permissions[8];
static uint32_t cursor,event_cursor,checkpoint_cursor,outputs[2];
static uint64_t start_time;
static void delay_cpu(unsigned c,const IvnDelayCpu* e) {
    IvaliceNativeCpuContext* p=&world.cpu[c];
    require(p->known==e->known && p->flags_known==e->flags_known,"delay validity");
    require(((p->cpsr^e->cpsr)&(0xffu|e->flags_known))==0,"delay known status/control");
    for(unsigned r=0;r<16;++r)if(e->known&(1u<<r))require(p->r[r]==e->r[r],"delay known register");
    require(p->depth==e->depth && !memcmp(p->frames,e->frames,p->depth*sizeof(IvnFrame)),"delay exact frames");
    require(p->steps==origin.cpu[c].steps+e->steps,"delay instruction count");
}
static void observe(void) {
    while(event_cursor<world.event_count) {
        const IvnEvent* e=&world.events[event_cursor++];int k=-1;
        if(e->kind==IVN_DELAY_BEGIN)k=0;
        else if(e->kind==IVN_DELAY_END)k=1;
        else if(e->kind==IVN_RETURNED && e->pc==ivn_delay_site.pc+2)k=2;
        if(k<0)continue;
        require(checkpoint_cursor<active_schedule->checkpoint_count,"extra lifecycle");
        const IvnDelayCheckpoint* x=&active_schedule->checkpoints[checkpoint_cursor++];
        require(x->kind==(unsigned)k && x->time+start_time==e->time,"lifecycle order/time");
        delay_cpu(0,&x->cpu[0]);delay_cpu(1,&x->cpu[1]);
        if(k<2)require(world.cpu[1].depth==origin.cpu[1].depth+1,"completion retained caller");
    }
}
static IvnResult delay_step(IvnWorld* w,unsigned c,void* unused) {
    (void)unused;require(w==&world,"actual world");observe();
    require(cursor<active_schedule->retired_count,"unexpected continuation instruction");
    const IvnDelayRetirement* r=&active_schedule->retired[cursor];
    require(r->cpu==c && r->pc==world.cpu[c].r[15],"independent retirement order");
    uint32_t old_events=world.event_count;IvaliceNativeCpuContext peer=world.cpu[c^1];
    IvnResult z=ivn_arm_step(&bridge,c);if(z!=IVN_OK)return z;++cursor;
    require(!memcmp(&peer,&world.cpu[c^1],sizeof(peer)),"peer CPU isolation");observe();
    for(unsigned i=old_events;i<world.event_count;++i)if(world.events[i].kind==IVN_IO_WRITE) {
        ++outputs[c];
        if(outputs[c]==(c?1u:2u)) {
            require(world.cpu[c].r[15]==active_schedule->cpu[c].r[15],"declared connected stop");
            if(c)require(checkpoint_cursor==3 && !world.port_pending.active,"no premature signal");
            world.cpu[c].halted=1;
        }
    }
    return IVN_OK;
}
static uint32_t flat(unsigned cpu,uint32_t guest) {
    unsigned count=0;uint32_t value=0;
    for(size_t i=0;i<world.map_count;++i) {
        const IvnMap* m=&world.maps[i];
        if(m->cpu==cpu && guest>=m->guest && (uint64_t)guest<m->guest+(uint64_t)m->size) {++count;value=m->physical+guest-m->guest-0x10000000u;}
    }
    require(count==1,"continuation physical map");return value;
}
static void final_memory(void) {
    uint32_t offset=0;
    for(unsigned r=0;r<world.region_count;++r) {
        uint32_t n=regions[r].size;uint8_t *eb=malloc(n),*es=malloc(n),*ep=malloc(n);require(eb && es && ep,"oracle allocation");
        memcpy(eb,saved_bytes[r],n);memcpy(es,saved_state[r],n);memcpy(ep,saved_permissions[r],n);
        for(unsigned j=0;j<active_schedule->patch_count;++j) {
            const IvnDelayPatch* p=&active_schedule->patches[j];
            if(p->offset>=offset && (uint64_t)p->offset+p->width<=offset+(uint64_t)n)for(unsigned k=0;k<p->width;++k) {
                es[p->offset-offset+k]=(uint8_t)p->state;
                if(p->state==IVN_KNOWN)eb[p->offset-offset+k]=(uint8_t)(p->value>>(8*k));
            }
        }
        for(unsigned j=0;j<active_schedule->retired_count;++j) {
            const IvnDelayRetirement* p=&active_schedule->retired[j];uint32_t a=flat(p->cpu,p->pc);
            unsigned length=p->cpu==1 && (p->pc==ivn_delay_site.pc || p->pc==ivn_delay_site.pc+2)?2:4;
            if(a>=offset && (uint64_t)a+length<=offset+(uint64_t)n)memset(ep+a-offset,IVN_R|IVN_X,length);
        }
        require(!memcmp(es,regions[r].state,n) && !memcmp(ep,regions[r].permissions,n),"all masks/permissions");
        for(uint32_t j=0;j<n;++j)if(es[j]==IVN_KNOWN)require(eb[j]==regions[r].bytes[j],"all known memory");
        for(unsigned j=0;j<GUARD;++j)require(allocations[r][j]==0xcd && allocations[r][GUARD+n+j]==0xcd,"continued physical guards");
        free(eb);free(es);free(ep);offset+=n;
    }
}
void ivn_delay_continue(IvnWorld* w,IvnArmBridge* b,unsigned case_index) {
    require(w==&world && b==&bridge,"preserved handoff objects");origin=world;origin_bridge=bridge;
    for(unsigned r=0;r<world.region_count;++r) {
        uint32_t n=regions[r].size;saved_bytes[r]=malloc(n);saved_state[r]=malloc(n);saved_permissions[r]=malloc(n);
        require(saved_bytes[r] && saved_state[r] && saved_permissions[r],"checkpoint allocation");
        memcpy(saved_bytes[r],regions[r].bytes,n);memcpy(saved_state[r],regions[r].state,n);memcpy(saved_permissions[r],regions[r].permissions,n);
    }
    unsigned ran=0;
    for(unsigned index=0;index<ivn_delay_schedule_count;++index) {
        active_schedule=&ivn_delay_schedules[index];if(active_schedule->case_index!=case_index)continue;
#ifdef IVN_PROTOCOL_EXTENSION
        if(active_schedule->first!=0 || active_schedule->quantum!=1)continue;
#endif
        world=origin;bridge=origin_bridge; /* Actual checkpoint fork, never expected state. */
        for(unsigned r=0;r<world.region_count;++r) {
            memcpy(regions[r].bytes,saved_bytes[r],regions[r].size);memcpy(regions[r].state,saved_state[r],regions[r].size);memcpy(regions[r].permissions,saved_permissions[r],regions[r].size);
        }
        world.port_delay=ivn_delay_site;world.next_cpu=active_schedule->first;world.remaining=0;
        world.quantum[0]=world.quantum[1]=active_schedule->quantum;
        world.time_limit=world.now+ivn_delay_limit;world.turn_limit=world.turns+ivn_delay_limit;
        for(unsigned c=0;c<2;++c) {world.cpu[c].step_limit=world.cpu[c].steps+ivn_delay_limit;world.cpu[c].memory_limit=world.cpu[c].memory_ops+ivn_delay_limit;}
        world.cpu[1].delay_limit=ivn_delay_site.max_ticks;ivn_delay_banks(&bridge);
        cursor=checkpoint_cursor=0;event_cursor=origin.event_count;outputs[0]=outputs[1]=0;start_time=world.now;
        const IvnNativeStep steps[2]={delay_step,delay_step};require(ivn_run_counted(&world,steps,NULL)==IVN_DONE,"connected termination");observe();
        require(cursor==active_schedule->retired_count && checkpoint_cursor==3 && world.now==start_time+active_schedule->time &&
            world.turns==origin.turns+cursor,"complete instruction/time accounting");
        require(world.event_count==origin.event_count+active_schedule->event_count,"complete event count");
        for(unsigned j=0;j<active_schedule->event_count;++j) {
            IvnEvent expected=active_schedule->events[j];expected.time+=start_time;
            const IvnEvent* e=&world.events[origin.event_count+j];
            require(e->kind==expected.kind && e->cpu==expected.cpu && e->pc==expected.pc && e->a==expected.a && e->b==expected.b && e->time==expected.time,"complete independent event ordering");
        }
        for(unsigned c=0;c<2;++c) {
            delay_cpu(c,&active_schedule->cpu[c]);uint32_t hash=origin_bridge.path_hash[c];
            for(unsigned j=0;j<cursor;++j)if(active_schedule->retired[j].cpu==c)hash=(hash^active_schedule->retired[j].pc)*16777619u;
            require(bridge.path_hash[c]==hash && bridge.compiled_instructions[c]==origin_bridge.compiled_instructions[c]+active_schedule->cpu[c].steps &&
                world.cpu[c].memory_ops==origin.cpu[c].memory_ops+active_schedule->cpu[c].memory_ops,"native counters/path");
            IvnBank expected[3];memcpy(expected,origin.cpu[c].banks,sizeof(expected));if(c) {expected[2].known&=~2u;expected[2].spsr_known=0;}
            require(!memcmp(expected,world.cpu[c].banks,sizeof(expected)),"bank preservation/validity");
            require(world.cpu[c].halted && !world.cpu[c].blocked && !world.cpu[c].deadline,"stable bounded stop");
        }
        require(!world.port_pending.active && world.cpu[1].delay_used==ivn_delay_site.max_ticks && outputs[0]==2 && outputs[1]==1,"one request only");
        require(!memcmp(&world.ipc,&active_schedule->ipc,sizeof(world.ipc)),"complete IPC result");final_memory();++ran;
        printf("NATIVE_DELAY_CASE_PASS case=%u first=%u quantum=%u continued_steps=%u\n",case_index,active_schedule->first,active_schedule->quantum,cursor);
#ifdef IVN_PROTOCOL_EXTENSION
        ivn_protocol_continue(&world,&bridge,case_index);
#endif
    }
#ifdef IVN_PROTOCOL_EXTENSION
    require(ran==1,"one actual checked setup per parameter case");
#else
    require(ran==6,"all frozen schedules");
#endif
    for(unsigned r=0;r<world.region_count;++r) {free(saved_bytes[r]);free(saved_state[r]);free(saved_permissions[r]);}
}
