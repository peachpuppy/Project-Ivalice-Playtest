/* Explicit private extension: fork actual verified state, never an oracle seed. */
#include "ivalice_native_protocol_case.h"
#define IVN_PROTOCOL_EXTENSION 1
#include "native_delay_harness.c"
#include "ivalice_native_journal.h"
static IvnWorld protocol_origin;
static IvnArmBridge protocol_bridge;
static uint8_t *protocol_bytes[8],*protocol_state[8],*protocol_permissions[8];
static IvnEvent protocol_storage[512];
static IvnEventJournal protocol_journal;
static const IvnDelaySchedule* protocol_case;
static unsigned protocol_cursor,protocol_event,protocol_checkpoint;
static unsigned protocol_requests,protocol_completions,protocol_wrappers,protocol_outputs[2],protocol_returns[2];
static uint64_t protocol_time;
static void protocol_cpu(unsigned c,const IvnDelayCpu* e) {
    const IvaliceNativeCpuContext* p=&world.cpu[c];
    require(p->known==e->known && p->flags_known==e->flags_known,"protocol CPU validity");
    require(!((p->cpsr^e->cpsr)&(0xffu|e->flags_known)),"protocol known status/control");
    for(unsigned r=0;r<16;++r)if(e->known&(1u<<r))require(p->r[r]==e->r[r],"protocol known register");
    require(p->depth==e->depth && !memcmp(p->frames,e->frames,p->depth*sizeof(IvnFrame)),"protocol ordered frames");
    require(p->steps==protocol_origin.cpu[c].steps+e->steps,"protocol CPU retirement");
}
static void protocol_observe(void) {
    while(protocol_event<world.event_count) {
        const IvnEvent* e=&world.events[protocol_event++];int k=-1;
        if(e->kind==IVN_DELAY_BEGIN) {k=0;require(++protocol_requests<=8,"protocol request budget");}
        else if(e->kind==IVN_DELAY_END) {k=1;++protocol_completions;}
        else if(e->kind==IVN_RETURNED && e->pc==ivn_delay_site.pc+2) {k=2;++protocol_wrappers;}
        else if(e->kind==IVN_IO_WRITE) {k=3;++protocol_outputs[e->cpu];}
        else if(e->kind==IVN_RETURNED && e->b==protocol_origin.cpu[e->cpu].depth) {
            unsigned c=e->cpu;const IvaliceNativeCpuContext* p=&world.cpu[c];
            const IvnFrame* f=&protocol_origin.cpu[c].frames[protocol_origin.cpu[c].depth-1];
            require(!protocol_returns[c] && p->depth+1==protocol_origin.cpu[c].depth && e->a==f->tag &&
                p->r[15]==f->tag && p->r[13]==f->sp,"protocol exact root return");
            ++protocol_returns[c];world.cpu[c].halted=1;k=4+(int)c;
        }
        if(k<0)continue;
        require(protocol_checkpoint<protocol_case->checkpoint_count,"protocol extra checkpoint");
        const IvnDelayCheckpoint* x=&protocol_case->checkpoints[protocol_checkpoint++];
        require(x->kind==(unsigned)k && x->time+protocol_time==e->time,"protocol checkpoint order/time");
        protocol_cpu(0,&x->cpu[0]);protocol_cpu(1,&x->cpu[1]);
        if(k<2)require(world.cpu[1].depth==protocol_origin.cpu[1].depth+1,"protocol service retains wrapper frame");
    }
}
static void protocol_flush(void) {
    protocol_observe();ok(ivn_journal_drain(&protocol_journal,&world));protocol_event=0;
}
static IvnResult protocol_step(IvnWorld* w,unsigned c,void* unused) {
    (void)unused;require(w==&world,"protocol actual world");protocol_flush();
    require(world.event_count==0 && world.event_limit==256,"protocol whole-operation batch room");
    require(protocol_cursor<protocol_case->retired_count,"protocol unexpected instruction");
    const IvnDelayRetirement* e=&protocol_case->retired[protocol_cursor];
    require(e->cpu==c && e->pc==world.cpu[c].r[15],"protocol independent instruction order");
    if(c==1 && e->pc==ivn_delay_site.pc)require(protocol_requests<8,"protocol ninth service prohibited");
    IvaliceNativeCpuContext peer=world.cpu[c^1];IvnResult z=ivn_arm_step(&bridge,c);
    if(z!=IVN_OK)return z;++protocol_cursor;
    require(!memcmp(&peer,&world.cpu[c^1],sizeof(peer)),"protocol peer CPU isolation");protocol_observe();return IVN_OK;
}
static void protocol_memory(void) {
    uint32_t offset=0;
    for(unsigned r=0;r<world.region_count;++r) {
        uint32_t n=regions[r].size;uint8_t* eb=malloc(n);uint8_t* es=malloc(n);uint8_t* ep=malloc(n);
        require(eb && es && ep,"protocol comparison allocation");
        memcpy(eb,protocol_bytes[r],n);memcpy(es,protocol_state[r],n);memcpy(ep,protocol_permissions[r],n);
        for(unsigned j=0;j<protocol_case->patch_count;++j) {
            const IvnDelayPatch* p=&protocol_case->patches[j];
            if(p->offset>=offset && (uint64_t)p->offset+p->width<=offset+(uint64_t)n)for(unsigned k=0;k<p->width;++k) {
                es[p->offset-offset+k]=(uint8_t)p->state;
                if(p->state==IVN_KNOWN)eb[p->offset-offset+k]=(uint8_t)(p->value>>(8*k));
            }
        }
        for(unsigned j=0;j<ivn_protocol_seal_count;++j) {
            const IvnDelayRetirement* p=&ivn_protocol_seals[j];uint32_t a=flat(p->cpu,p->pc);
            unsigned length=p->cpu==1 && (p->pc==ivn_delay_site.pc || p->pc==ivn_delay_site.pc+2)?2:4;
            if(a>=offset && (uint64_t)a+length<=offset+(uint64_t)n)memset(ep+a-offset,IVN_R|IVN_X,length);
        }
        require(!memcmp(es,regions[r].state,n) && !memcmp(ep,regions[r].permissions,n),"protocol all masks/permissions");
        for(uint32_t j=0;j<n;++j)if(es[j]==IVN_KNOWN)require(eb[j]==regions[r].bytes[j],"protocol all known memory");
        for(unsigned j=0;j<GUARD;++j)require(allocations[r][j]==0xcd && allocations[r][GUARD+n+j]==0xcd,"protocol physical guards");
        free(eb);free(es);free(ep);offset+=n;
    }
}
void ivn_protocol_continue(IvnWorld* w,IvnArmBridge* b,unsigned case_index) {
    require(w==&world && b==&bridge && case_index<2,"protocol actual handoff");
    protocol_origin=world;protocol_bridge=bridge;protocol_time=world.now;
    require(world.event_count==ivn_protocol_prefix_events[case_index],"protocol full checked prefix");
    for(unsigned c=0;c<2;++c)protocol_cpu(c,&ivn_protocol_starts[case_index][c]);
    for(unsigned r=0;r<world.region_count;++r) {
        uint32_t n=regions[r].size;protocol_bytes[r]=malloc(n);protocol_state[r]=malloc(n);protocol_permissions[r]=malloc(n);
        require(protocol_bytes[r] && protocol_state[r] && protocol_permissions[r],"protocol actual snapshot allocation");
        memcpy(protocol_bytes[r],regions[r].bytes,n);memcpy(protocol_state[r],regions[r].state,n);memcpy(protocol_permissions[r],regions[r].permissions,n);
    }
    unsigned ran=0;
    for(unsigned index=0;index<ivn_protocol_schedule_count;++index) {
        protocol_case=&ivn_protocol_schedules[index];if(protocol_case->case_index!=case_index)continue;
        world=protocol_origin;bridge=protocol_bridge; /* Only ACTUAL output seeds execution. */
        for(unsigned r=0;r<world.region_count;++r) {
            memcpy(regions[r].bytes,protocol_bytes[r],regions[r].size);memcpy(regions[r].state,protocol_state[r],regions[r].size);memcpy(regions[r].permissions,protocol_permissions[r],regions[r].size);
        }
        world.next_cpu=protocol_case->first;world.remaining=0;world.quantum[0]=world.quantum[1]=protocol_case->quantum;
        world.event_limit=256;world.ipc.event_limit=512; /* Observer budgets only; retain all counts/hardware. */
        world.time_limit=world.now+4096;world.turn_limit=world.turns+4096;
        for(unsigned c=0;c<2;++c) {
            world.cpu[c].halted=0;world.cpu[c].step_limit=world.cpu[c].steps+4096;world.cpu[c].memory_limit=world.cpu[c].memory_ops+4096;
        }
        world.cpu[1].delay_limit=world.cpu[1].delay_used+ivn_protocol_delay_budget;
        protocol_journal=(IvnEventJournal){protocol_storage,512,0};protocol_event=world.event_count;
        protocol_cursor=protocol_checkpoint=protocol_requests=protocol_completions=protocol_wrappers=0;
        protocol_outputs[0]=protocol_outputs[1]=protocol_returns[0]=protocol_returns[1]=0;
        const IvnNativeStep steps[2]={protocol_step,protocol_step};require(ivn_run_counted(&world,steps,NULL)==IVN_DONE,"protocol connected termination");protocol_flush();
        require(protocol_cursor==protocol_case->retired_count && protocol_checkpoint==protocol_case->checkpoint_count &&
            world.now==protocol_time+protocol_case->time && world.turns==protocol_origin.turns+protocol_cursor,"protocol complete bounds/accounting");
        require(protocol_requests==8 && protocol_completions==8 && protocol_wrappers==8 && protocol_outputs[0]==7 && protocol_outputs[1]==7 &&
            protocol_returns[0]==1 && protocol_returns[1]==1 && !world.port_pending.active,"protocol exact communication/returns");
        require(protocol_journal.count==protocol_origin.event_count+protocol_case->event_count && protocol_journal.count<=410,"protocol lossless lifetime count");
        for(unsigned j=0;j<protocol_journal.count;++j) {
            IvnEvent expected=j<protocol_origin.event_count?protocol_origin.events[j]:protocol_case->events[j-protocol_origin.event_count];
            if(j>=protocol_origin.event_count)expected.time+=protocol_time;
            const IvnEvent* e=&protocol_journal.events[j];
            require(e->kind==expected.kind && e->cpu==expected.cpu && e->pc==expected.pc && e->a==expected.a && e->b==expected.b && e->time==expected.time,"protocol complete cumulative history");
        }
        for(unsigned c=0;c<2;++c) {
            protocol_cpu(c,&protocol_case->cpu[c]);uint32_t hash=protocol_bridge.path_hash[c];
            for(unsigned j=0;j<protocol_cursor;++j)if(protocol_case->retired[j].cpu==c)hash=(hash^protocol_case->retired[j].pc)*16777619u;
            require(bridge.path_hash[c]==hash && bridge.compiled_instructions[c]==protocol_bridge.compiled_instructions[c]+protocol_case->cpu[c].steps &&
                world.cpu[c].memory_ops==protocol_origin.cpu[c].memory_ops+protocol_case->cpu[c].memory_ops,"protocol native counters/path");
            require(!memcmp(world.cpu[c].banks,protocol_origin.cpu[c].banks,sizeof(world.cpu[c].banks)),"protocol bank validity/preservation");
            require(world.cpu[c].halted && !world.cpu[c].blocked && !world.cpu[c].deadline,"protocol parked exact return");
        }
        require(world.cpu[1].delay_used==protocol_origin.cpu[1].delay_used+ivn_protocol_delay_budget,"protocol exact aggregate delay");
        require(!memcmp(&world.ipc,&protocol_case->ipc,sizeof(world.ipc)),"protocol complete IPC state");protocol_memory();++ran;
        printf("NATIVE_PROTOCOL_CASE_PASS case=%u first=%u quantum=%u steps=%u events=%zu\n",case_index,protocol_case->first,protocol_case->quantum,protocol_cursor,protocol_journal.count);
#ifdef IVN_POST_SYNC_EXTENSION
        ivn_post_sync_continue(&world,&bridge,case_index,protocol_case->first,protocol_case->quantum,&protocol_journal);
#endif
    }
    require(ran==6,"protocol full schedule matrix");
    for(unsigned r=0;r<world.region_count;++r) {free(protocol_bytes[r]);free(protocol_state[r]);free(protocol_permissions[r]);}
}
