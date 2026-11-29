/* Continue actual accepted output; independent private cases are comparisons. */
#include "ivalice_native_post_sync_case.h"
#include "ivalice_native_segment.h"
#define IVN_POST_SYNC_EXTENSION 1
#include "native_protocol_harness.c"
static const IvnPostSyncCase* post_case;
static IvnWorld post_origin;static IvnArmBridge post_bridge;
static uint8_t *post_bytes[8],*post_state[8],*post_permissions[8];
static IvnEventJournal* post_journal;
static IvnEvent post_history[512];
static unsigned post_cursor,post_producer_checked,post_consumer,post_begin;
static void post_cpu(unsigned c,const IvnDelayCpu* e) {
    const IvaliceNativeCpuContext* p=&world.cpu[c];
    require(p->known==e->known && p->flags_known==e->flags_known,"post-sync CPU validity");
    require(!((p->cpsr^e->cpsr)&(255u|e->flags_known)),"post-sync known status/control");
    for(unsigned r=0;r<16;++r)if(e->known&(1u<<r))require(p->r[r]==e->r[r],"post-sync known register");
    require(p->depth==e->depth && !memcmp(p->frames,e->frames,p->depth*sizeof(IvnFrame)),"post-sync ordered frames");
    require(p->steps==post_origin.cpu[c].steps+e->steps && p->memory_ops==post_origin.cpu[c].memory_ops+e->memory_ops,"post-sync CPU accounting");
    require(!memcmp(p->banks,post_origin.cpu[c].banks,sizeof(p->banks)),"post-sync bank preservation/validity");
}
static void post_memory(const IvnDelayPatch* patches,unsigned count,const IvnDelayRetirement* seals,unsigned seal_count) {
    uint32_t offset=0;
    for(unsigned r=0;r<world.region_count;++r) {
        uint32_t n=regions[r].size;uint8_t *eb=malloc(n),*es=malloc(n),*ep=malloc(n);
        require(eb && es && ep,"post-sync comparison allocation");
        memcpy(eb,post_bytes[r],n);memcpy(es,post_state[r],n);memcpy(ep,post_permissions[r],n);
        for(unsigned j=0;j<count;++j) {
            const IvnDelayPatch* p=&patches[j];
            if(p->offset>=offset && (uint64_t)p->offset+p->width<=offset+(uint64_t)n)for(unsigned k=0;k<p->width;++k) {
                es[p->offset-offset+k]=(uint8_t)p->state;
                if(p->state==IVN_KNOWN)eb[p->offset-offset+k]=(uint8_t)(p->value>>(8*k));
            }
        }
        for(unsigned j=0;j<seal_count;++j) {
            uint32_t a=flat(seals[j].cpu,seals[j].pc);
            unsigned length=seals[j].cpu==1 && (seals[j].pc==ivn_delay_site.pc || seals[j].pc==ivn_delay_site.pc+2)?2:4;
            if(a>=offset && (uint64_t)a+length<=offset+(uint64_t)n)memset(ep+a-offset,IVN_R|IVN_X,length);
        }
        require(!memcmp(es,regions[r].state,n) && !memcmp(ep,regions[r].permissions,n),"post-sync complete masks/permissions");
        for(uint32_t j=0;j<n;++j)if(es[j]==IVN_KNOWN)require(eb[j]==regions[r].bytes[j],"post-sync complete known memory");
        for(unsigned j=0;j<GUARD;++j)require(allocations[r][j]==0xcd && allocations[r][GUARD+n+j]==0xcd,"post-sync guards");
        free(eb);free(es);free(ep);offset+=n;
    }
}
static void post_shared(void) {
    unsigned found=0;uint32_t value=0;
    for(unsigned r=0;r<world.region_count;++r) {
        uint32_t a=post_case->shared_physical,n=post_case->shared_width;
        if(a>=regions[r].physical && (uint64_t)a+n<=regions[r].physical+(uint64_t)regions[r].size) {
            unsigned offset=a-regions[r].physical;++found;
            for(unsigned k=0;k<n;++k) {require(regions[r].state[offset+k]==IVN_KNOWN,"post-sync produced input initialized");value|=(uint32_t)regions[r].bytes[offset+k]<<(8*k);}
        }
    }
    require(found==1 && value==post_case->shared_value,"post-sync actual shared producer value");
}
static IvnResult post_step(IvnWorld* w,unsigned c,void* arg) {
    (void)arg;require(w==&world,"post-sync actual world");ok(ivn_journal_drain(post_journal,w));
    if(post_cursor==45 && !post_producer_checked) {
        require(world.now==post_origin.now+45 && world.turns==post_origin.turns+45,"post-sync exact held-peer prefix");
        post_cpu(0,&post_case->producer[0]);post_cpu(1,&post_case->producer[1]);post_shared();
        post_memory(post_case->producer_patches,post_case->producer_patch_count,post_case->producer_seals,post_case->producer_seal_count);
        ++post_producer_checked;
    }
    require(post_cursor<post_case->run.retired_count,"post-sync extra instruction");
    const IvnDelayRetirement* e=&post_case->run.retired[post_cursor];
    require(e->cpu==c && e->pc==w->cpu[c].r[15] && !(c==0 && e->pc==post_case->stop_pc),"post-sync exact retirement and forbidden stop");
    if(c==1 && e->pc==ivn_delay_site.pc)require(!post_begin++ && !world.port_pending.active,"post-sync second request forbidden");
    int consumer=c==1 && e->pc==post_case->consumer_pc;if(consumer) {require(!post_consumer,"post-sync repeated consumer");post_shared();}
    IvaliceNativeCpuContext peer=world.cpu[c^1];IvnResult z=ivn_arm_step(&bridge,c);
    if(z!=IVN_OK)return z;
    require(!memcmp(&peer,&world.cpu[c^1],sizeof(peer)),"post-sync peer CPU isolation");
    if(consumer) {unsigned r=post_case->consumer_reg;require(r<15 && (world.cpu[1].known&(1u<<r)) && world.cpu[1].r[r]==post_case->shared_value,"post-sync native consumer result");++post_consumer;}
    ++post_cursor;return IVN_OK;
}
void ivn_post_sync_continue(IvnWorld* w,IvnArmBridge* b,unsigned case_index,unsigned first,unsigned quantum,IvnEventJournal* journal) {
    require(w==&world && b==&bridge && journal && !world.event_count && !world.port_pending.active,"post-sync actual checked handoff");
    unsigned matched=0;
    for(unsigned i=0;i<ivn_post_sync_case_count;++i)if(ivn_post_sync_cases[i].run.case_index==case_index && ivn_post_sync_cases[i].run.first==first && ivn_post_sync_cases[i].run.quantum==quantum) {post_case=&ivn_post_sync_cases[i];++matched;}
    require(matched==1 && world.now==post_case->start_time && world.turns==post_case->start_turns && journal->count==post_case->start_history,"post-sync exact cumulative handoff");
    require(world.cpu[1].delay_used==post_case->start_delay,"post-sync cumulative prior delay");
    post_origin=world;post_bridge=bridge;post_journal=journal;
    require(journal->count<=512 && journal->capacity==512,"post-sync fixed journal capacity");
    memcpy(post_history,journal->events,journal->count*sizeof(IvnEvent));
    for(unsigned c=0;c<2;++c) {
        require(world.cpu[c].steps==post_case->start_steps[c] && world.cpu[c].memory_ops==post_case->start_memory[c] && world.cpu[c].halted && !world.cpu[c].blocked && !world.cpu[c].deadline,"post-sync checked return state");
        post_cpu(c,&post_case->start[c]);
        world.cpu[c].halted=0;world.cpu[c].step_limit=world.cpu[c].steps+4096;world.cpu[c].memory_limit=world.cpu[c].memory_ops+4096;
    }
    world.time_limit=world.now+4096;world.turn_limit=world.turns+4096;
    world.port_delay.max_ticks=post_case->max_ticks;world.cpu[1].delay_limit=world.cpu[1].delay_used+post_case->max_ticks;
    for(unsigned r=0;r<world.region_count;++r) {
        unsigned n=regions[r].size;post_bytes[r]=malloc(n);post_state[r]=malloc(n);post_permissions[r]=malloc(n);
        require(post_bytes[r] && post_state[r] && post_permissions[r],"post-sync actual snapshot allocation");
        memcpy(post_bytes[r],regions[r].bytes,n);memcpy(post_state[r],regions[r].state,n);memcpy(post_permissions[r],regions[r].permissions,n);
    }
    post_cursor=post_producer_checked=post_consumer=post_begin=0;
    const IvnNativeSegment plan={0,45,first,quantum,0,post_case->stop_pc};const IvnNativeStep callbacks[2]={post_step,post_step};
    require(ivn_run_segment(&world,callbacks,NULL,&plan)==IVN_DONE,"post-sync global pre-dispatch termination");ok(ivn_journal_drain(journal,&world));
    require(post_cursor==post_case->run.retired_count && post_cursor==141 && post_producer_checked==1 && post_consumer==1 && post_begin==1,"post-sync exact scope");
    require(world.now==post_origin.now+post_case->run.time && world.turns==post_origin.turns+post_cursor,"post-sync complete clock/turn bounds");
    for(unsigned c=0;c<2;++c) {
        post_cpu(c,&post_case->run.cpu[c]);uint32_t hash=post_bridge.path_hash[c];
        for(unsigned j=0;j<post_cursor;++j)if(post_case->run.retired[j].cpu==c)hash=(hash^post_case->run.retired[j].pc)*16777619u;
        require(bridge.path_hash[c]==hash && bridge.compiled_instructions[c]==post_bridge.compiled_instructions[c]+post_case->run.cpu[c].steps,"post-sync native path/accounting");
        require(!world.cpu[c].halted && world.cpu[c].blocked==(c==1),"post-sync active endpoint");
    }
    const IvnPortDelayPending* p=&post_case->pending;
    require(world.port_pending.active==p->active && world.port_pending.depth==p->depth && world.port_pending.sp==p->sp && world.port_pending.lr==p->lr && world.port_pending.control==p->control && !memcmp(world.port_pending.frames,p->frames,p->depth*sizeof(IvnFrame)),"post-sync exact pending service frames/control");
    require(world.cpu[1].deadline==post_case->deadline && world.now<world.cpu[1].deadline && world.cpu[1].continuation==ivn_delay_site.pc+2 && world.cpu[1].delay_used==post_origin.cpu[1].delay_used+post_case->max_ticks,"post-sync pending deadline/aggregate");
    require(!world.cpu[0].deadline && world.cpu[0].delay_used==post_origin.cpu[0].delay_used,"post-sync host service isolation");
    require(journal->count==post_case->start_history+post_case->run.event_count && journal->count<=428,"post-sync complete lifetime history");
    require(!memcmp(post_history,journal->events,post_case->start_history*sizeof(IvnEvent)),"post-sync prior history retained exactly");
    for(unsigned j=0;j<post_case->run.event_count;++j) {
        IvnEvent expected=post_case->run.events[j];expected.time+=post_origin.now;
        const IvnEvent* e=&journal->events[post_case->start_history+j];
        require(e->kind==expected.kind && e->cpu==expected.cpu && e->pc==expected.pc && e->a==expected.a && e->b==expected.b && e->time==expected.time,"post-sync communication/lifecycle order");
        require(e->kind!=IVN_DELAY_END,"post-sync no idle completion");
    }
    require(!memcmp(&world.ipc,&post_case->run.ipc,sizeof(world.ipc)),"post-sync complete IPC");
    post_memory(post_case->run.patches,post_case->run.patch_count,post_case->seals,post_case->seal_count);
    for(unsigned r=0;r<world.region_count;++r) {free(post_bytes[r]);free(post_state[r]);free(post_permissions[r]);}
    printf("NATIVE_POST_SYNC_CASE_PASS case=%u first=%u quantum=%u steps=%u history=%zu pending=1\n",case_index,first,quantum,post_cursor,journal->count);
}
