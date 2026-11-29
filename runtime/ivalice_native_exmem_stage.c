#include "ivalice_native_exmem_stage.h"
#include <stdlib.h>
#include <string.h>

#define GUARD 16u
static int overlap(const void* a,size_t n,const void* b,size_t m) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n>UINTPTR_MAX-x || m>UINTPTR_MAX-y || (n && m && x<y+m && y<x+n);
}
/* Input world and journal have already passed their checked span validation. */
static int touches(const void* p,size_t n,const IvnWorld* w,const IvnEventJournal* j) {
    if(overlap(p,n,w,sizeof(*w)) || overlap(p,n,j,sizeof(*j)) ||
       overlap(p,n,j->events,j->capacity*sizeof(IvnEvent)) ||
       overlap(p,n,w->regions,w->region_count*sizeof(IvnRegion)) ||
       overlap(p,n,w->maps,w->map_count*sizeof(IvnMap)) ||
       overlap(p,n,w->targets,w->target_count*sizeof(IvnTarget)))return 1;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=w->regions+i;
        if(overlap(p,n,r->bytes,r->size) || overlap(p,n,r->state,r->size) ||
           overlap(p,n,r->permissions,r->size))return 1;
    }
    return 0;
}
IvnResult ivn_state_storage_separate(const void* p,size_t n,const IvnWorld* w,const IvnEventJournal* j) {
    IvnResult z=ivn_journal_reserve(j,w,0);if(z!=IVN_OK)return z;
    if(!p || !n || n>UINTPTR_MAX-(uintptr_t)p)return IVN_INVALID;
    return touches(p,n,w,j)?IVN_INVALID:IVN_OK;
}
static int separate(const IvnWorld* a,const IvnEventJournal* aj,const IvnWorld* b,const IvnEventJournal* bj) {
    if(touches(a,sizeof(*a),b,bj) || touches(aj,sizeof(*aj),b,bj) ||
       touches(aj->events,aj->capacity*sizeof(IvnEvent),b,bj) ||
       touches(a->regions,a->region_count*sizeof(IvnRegion),b,bj) ||
       touches(a->maps,a->map_count*sizeof(IvnMap),b,bj) ||
       touches(a->targets,a->target_count*sizeof(IvnTarget),b,bj))return 0;
    for(size_t i=0;i<a->region_count;++i) {
        const IvnRegion* r=a->regions+i;
        if(touches(r->bytes,r->size,b,bj) || touches(r->state,r->size,b,bj) ||
           touches(r->permissions,r->size,b,bj))return 0;
    }
    return 1;
}
/* A deep copy preserves guest aliases through maps, never aliases between host
 * byte/mask/permission storage or descriptor arrays. Refuse such inputs. */
static int copyable(const IvnWorld* w) {
    if(overlap(w->regions,w->region_count*sizeof(IvnRegion),w->maps,w->map_count*sizeof(IvnMap)) ||
       overlap(w->regions,w->region_count*sizeof(IvnRegion),w->targets,w->target_count*sizeof(IvnTarget)) ||
       overlap(w->maps,w->map_count*sizeof(IvnMap),w->targets,w->target_count*sizeof(IvnTarget)))return 0;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=w->regions+i;const uint8_t* p[3]={r->bytes,r->state,r->permissions};
        for(unsigned k=0;k<3;++k) {
            if(overlap(p[k],r->size,w->regions,w->region_count*sizeof(IvnRegion)) ||
               overlap(p[k],r->size,w->maps,w->map_count*sizeof(IvnMap)) ||
               overlap(p[k],r->size,w->targets,w->target_count*sizeof(IvnTarget)))return 0;
            for(unsigned m=0;m<k;++m)if(overlap(p[k],r->size,p[m],r->size))return 0;
            for(size_t j=0;j<i;++j) {
                const IvnRegion* s=w->regions+j;
                if(overlap(p[k],r->size,s->bytes,s->size) || overlap(p[k],r->size,s->state,s->size) ||
                   overlap(p[k],r->size,s->permissions,s->size))return 0;
            }
        }
    }
    return 1;
}
IvnResult ivn_state_separate(const IvnWorld* a,const IvnEventJournal* aj,const IvnWorld* b,const IvnEventJournal* bj) {
    IvnResult z=ivn_journal_reserve(aj,a,0);if(z!=IVN_OK)return z;
    z=ivn_journal_reserve(bj,b,0);if(z!=IVN_OK)return z;
    return copyable(a) && copyable(b) && separate(a,aj,b,bj)?IVN_OK:IVN_INVALID;
}
void ivn_state_release(IvnStateCopy* s) {
    if(!s)return;
    if(s->allocations)for(size_t i=0;i<s->count*3;++i)free(s->allocations[i]);
    free(s->allocations);free(s->sizes);free(s->regions);free(s->maps);free(s->targets);free(s->events);
    memset(s,0,sizeof(*s));
}
IvnResult ivn_state_copy(IvnStateCopy* out,const IvnWorld* w,const IvnEventJournal* j) {
    if(!out)return IVN_INVALID;
    IvnResult z=ivn_journal_reserve(j,w,0);if(z!=IVN_OK)return z;
    if(touches(out,sizeof(*out),w,j) || !copyable(w))return IVN_INVALID;
    /* Destination must be unused. Deliberately bounded observer allocation;
     * this is not a guest address-space allocator or a state deserializer. */
    if(out->regions || out->maps || out->targets || out->events || out->allocations || out->sizes ||
       out->count || out->map_count || out->target_count || out->journal_capacity ||
       w->region_count>1024 || w->map_count>8192 || w->target_count>65536 || j->capacity>65536)return IVN_INVALID;
    size_t total=0;
    for(size_t i=0;i<w->region_count;++i) {
        if(w->regions[i].size>64u*1024u*1024u-total)return IVN_LIMIT;
        total+=w->regions[i].size;
    }
    IvnStateCopy s={0};s.count=w->region_count;s.map_count=w->map_count;
    s.target_count=w->target_count;s.journal_capacity=j->capacity;
    s.regions=calloc(s.count,sizeof(IvnRegion));s.maps=calloc(w->map_count,sizeof(IvnMap));
    s.targets=calloc(w->target_count,sizeof(IvnTarget));s.events=calloc(j->capacity,sizeof(IvnEvent));
    s.allocations=calloc(s.count*3,sizeof(uint8_t*));
    s.sizes=calloc(s.count,sizeof(uint32_t));
    if(!s.regions || !s.maps || (w->target_count && !s.targets) || !s.events || !s.allocations || !s.sizes)goto allocation_failed;
    s.world=*w;
    memcpy(s.maps,w->maps,w->map_count*sizeof(IvnMap));
    if(w->target_count)memcpy(s.targets,w->targets,w->target_count*sizeof(IvnTarget));
    for(size_t i=0;i<s.count;++i) {
        const IvnRegion* r=w->regions+i;s.regions[i]=*r;s.sizes[i]=r->size;
        const uint8_t* input[3]={r->bytes,r->state,r->permissions};
        uint8_t** output[3]={&s.regions[i].bytes,&s.regions[i].state,&s.regions[i].permissions};
        for(unsigned k=0;k<3;++k) {
            uint8_t* p=malloc((size_t)r->size+GUARD*2);if(!p)goto allocation_failed;
            s.allocations[i*3+k]=p;memset(p,0xcd,(size_t)r->size+GUARD*2);
            *output[k]=p+GUARD;memcpy(p+GUARD,input[k],r->size);
        }
    }
    memcpy(s.events,j->events,j->count*sizeof(IvnEvent));
    s.world.regions=s.regions;s.world.maps=s.maps;s.world.targets=s.targets;
    s.journal=(IvnEventJournal){s.events,j->capacity,j->count};*out=s;return IVN_OK;
allocation_failed:
    ivn_state_release(&s);return IVN_LIMIT;
}
IvnResult ivn_state_guards(const IvnStateCopy* s) {
    if(!s || s->world.regions!=s->regions || s->world.maps!=s->maps || s->world.targets!=s->targets ||
       s->world.region_count!=s->count || s->world.map_count!=s->map_count || s->world.target_count!=s->target_count ||
       !s->journal.capacity || s->journal.capacity>s->journal_capacity || s->journal.count>s->journal_capacity ||
       s->journal.events!=s->events || !s->allocations || !s->sizes)return IVN_INVALID;
    for(size_t i=0;i<s->count;++i)for(unsigned k=0;k<3;++k) {
        const uint8_t* p=s->allocations[i*3+k];const IvnRegion* r=s->regions+i;
        const uint8_t* actual=k==0?r->bytes:k==1?r->state:r->permissions;
        if(!p || actual!=p+GUARD || r->size!=s->sizes[i])return IVN_INVALID;
        for(unsigned g=0;g<GUARD;++g)if(p[g]!=0xcd || p[GUARD+r->size+g]!=0xcd)return IVN_MEMORY;
    }
    return IVN_OK;
}
static int event_equal(const IvnEvent* a,const IvnEvent* b) {
    return a->kind==b->kind && a->cpu==b->cpu && a->pc==b->pc && a->a==b->a && a->b==b->b && a->time==b->time;
}
static int frame_equal(const IvnFrame* a,const IvnFrame* b) {
    return a->cpu==b->cpu && a->tag==b->tag && a->mode==b->mode && a->sp==b->sp;
}
int ivn_cpu_state_equal(const IvaliceNativeCpuContext* a,const IvaliceNativeCpuContext* b) {
    if(!a || !b)return 0;
#define SAME(f) if(a->f!=b->f)return 0
    SAME(id);SAME(known);SAME(cpsr);SAME(flags_known);SAME(depth);SAME(frame_limit);SAME(blocked);SAME(halted);
    SAME(steps);SAME(step_limit);SAME(memory_ops);SAME(memory_limit);SAME(delay_used);SAME(delay_limit);SAME(deadline);SAME(continuation);
    for(unsigned i=0;i<16;++i)SAME(r[i]);
    for(unsigned i=0;i<3;++i) {
        SAME(banks[i].sp);SAME(banks[i].lr);SAME(banks[i].known);SAME(banks[i].spsr);SAME(banks[i].spsr_known);SAME(banks[i].low);SAME(banks[i].high);
    }
    for(unsigned i=0;i<IVN_MAX_FRAMES;++i)if(!frame_equal(a->frames+i,b->frames+i))return 0;
#undef SAME
    return 1;
}
IvnResult ivn_state_equal(const IvnWorld* a,const IvnEventJournal* aj,const IvnWorld* b,const IvnEventJournal* bj) {
    IvnResult z=ivn_journal_reserve(aj,a,0);if(z!=IVN_OK)return z;
    z=ivn_journal_reserve(bj,b,0);if(z!=IVN_OK)return z;
#define SAME(f) if(a->f!=b->f)return IVN_INVALID
    for(unsigned i=0;i<2;++i)if(!ivn_cpu_state_equal(a->cpu+i,b->cpu+i))return IVN_INVALID;
    SAME(region_count);SAME(map_count);SAME(target_count);SAME(event_count);SAME(event_limit);
    SAME(now);SAME(time_limit);SAME(turns);SAME(turn_limit);SAME(next_cpu);SAME(remaining);SAME(prepared);SAME(external_quiescent);
    for(unsigned i=0;i<2;++i)SAME(quantum[i]);
    SAME(ipc.known);SAME(ipc.events);SAME(ipc.event_limit);
    for(unsigned c=0;c<2;++c) {
        SAME(ipc.count[c]);SAME(ipc.head[c]);SAME(ipc.last_received[c]);SAME(ipc.control[c]);SAME(ipc.sync[c]);
        SAME(ipc.interrupt_flags[c]);SAME(ipc.interrupt_enable[c]);SAME(ipc.master_enable[c]);
        for(unsigned i=0;i<16;++i)SAME(ipc.queue[c][i]);
        SAME(exmem.local_timing[c]);
    }
    SAME(exmem.profile);SAME(exmem.shared);SAME(exmem.cartridge_idle);
    SAME(delay.enabled);SAME(delay.cpu);SAME(delay.pc);SAME(delay.thumb);SAME(delay.mode);SAME(delay.instruction);
    SAME(delay.supervisor_low);SAME(delay.supervisor_size);SAME(delay.system_low);SAME(delay.system_size);
    SAME(port_delay.version);SAME(port_delay.cpu);SAME(port_delay.pc);SAME(port_delay.thumb);SAME(port_delay.mode);SAME(port_delay.instruction);SAME(port_delay.max_ticks);
    SAME(port_pending.active);SAME(port_pending.depth);SAME(port_pending.sp);SAME(port_pending.lr);SAME(port_pending.control);
    for(unsigned i=0;i<IVN_MAX_FRAMES;++i)if(!frame_equal(a->port_pending.frames+i,b->port_pending.frames+i))return IVN_INVALID;
    for(size_t i=0;i<a->region_count;++i) {
        SAME(regions[i].physical);SAME(regions[i].size);size_t n=a->regions[i].size;
        if(memcmp(a->regions[i].bytes,b->regions[i].bytes,n) || memcmp(a->regions[i].state,b->regions[i].state,n) ||
           memcmp(a->regions[i].permissions,b->regions[i].permissions,n))return IVN_INVALID;
    }
    for(size_t i=0;i<a->map_count;++i) {SAME(maps[i].cpu);SAME(maps[i].guest);SAME(maps[i].physical);SAME(maps[i].size);SAME(maps[i].permissions);}
    for(size_t i=0;i<a->target_count;++i) {SAME(targets[i].cpu);SAME(targets[i].pc);SAME(targets[i].thumb);SAME(targets[i].mode);}
#undef SAME
    if(aj->capacity!=bj->capacity || aj->count!=bj->count)return IVN_INVALID;
    for(size_t i=0;i<aj->count;++i)if(!event_equal(aj->events+i,bj->events+i))return IVN_INVALID;
    for(size_t i=0;i<a->event_count;++i)if(!event_equal(a->events+i,b->events+i))return IVN_INVALID;
    return IVN_OK;
}
static IvnResult case_key(const IvnExmemStageCase* p,unsigned* key) {
    static const uint32_t pairs[4][2]={{0,0x7f},{0xa093,0xa0e4},{0x4855,0x482a},{0xe8ff,0xe881}};
    if(!p || p->version!=IVN_EXMEM_STAGE_V1 || p->case_index>1 || p->first>1 || p->fixture>3 ||
       (p->quantum!=1 && p->quantum!=2 && p->quantum!=4) ||
       p->parameters.profile!=IVALICE_EXMEM_DS_IDLE_V1 || p->parameters.cartridge_idle!=1 ||
       p->parameters.view[0]!=pairs[p->fixture][0] || p->parameters.view[1]!=pairs[p->fixture][1])return IVN_INVALID;
    unsigned q=p->quantum==1?0:p->quantum==2?1:2;
    *key=(((p->case_index*2+p->first)*3+q)*4+p->fixture);return IVN_OK;
}
IvnResult ivn_exmem_stage_matrix(const IvnExmemStageCase* p,size_t n) {
    if(!p || n!=48)return IVN_INVALID;
    uint64_t keys=0;
    for(size_t i=0;i<n;++i) {
        unsigned k;IvnResult z=case_key(p+i,&k);if(z!=IVN_OK)return z;
        if(keys&(UINT64_C(1)<<k))return IVN_INVALID;
        keys|=UINT64_C(1)<<k;
    }
    return keys==((UINT64_C(1)<<48)-1)?IVN_OK:IVN_INVALID;
}
typedef struct Stage {
    const IvnNativeStep* steps;void* arg;IvnEventJournal* journal;const IvnExmemStageCase* plan;
    uint64_t origin,turns,steps0,steps1,memory0,memory1;unsigned retired,checkpoint;
    size_t history;
} Stage;
static IvnResult stage_step(IvnWorld* w,unsigned c,void* arg) {
    Stage* s=arg;const IvnExmemStageCase* p=s->plan;
    if(w->cpu[0].blocked || w->cpu[0].halted || w->cpu[1].halted ||
       (w->cpu[1].blocked && (!w->port_pending.active || w->cpu[1].deadline<=s->origin+149)))return IVN_UNSUPPORTED;
    IvnResult z=ivn_journal_drain(s->journal,w);if(z!=IVN_OK)return z;
    if(w->cpu[0].r[15]==p->checkpoint_pc && !s->checkpoint) {
        if(c || s->retired!=141 || w->now!=s->origin+141 || w->turns!=s->turns+141 ||
           w->cpu[0].steps!=s->steps0+120 || w->cpu[1].steps!=s->steps1+21 ||
           !w->port_pending.active || !w->cpu[1].blocked || w->cpu[1].deadline<=s->origin+149)return IVN_INVALID;
        z=ivn_state_equal(w,s->journal,p->before,p->before_history);if(z!=IVN_OK)return z;
        z=ivn_journal_reserve(s->journal,w,4);if(z!=IVN_OK)return z;
        if(w->cpu[0].memory_limit-w->cpu[0].memory_ops<4 || w->cpu[0].step_limit-w->cpu[0].steps<8 ||
           w->time_limit-w->now<8 || w->turn_limit-w->turns<8)return IVN_LIMIT;
        /* Read-only instruction provenance preflight; do not seal following BL. */
        for(unsigned i=0;i<8;++i) {
            z=ivn_check_instruction(w,0,p->checkpoint_pc+4*i,4,p->words[i]);if(z!=IVN_OK)return z;
        }
        IvaliceExmemState model={0};
        if(ivalice_exmem_init(&model,&p->parameters)!=IVALICE_EXMEM_OK)return IVN_UNSUPPORTED;
        w->exmem=model;s->checkpoint=1;s->memory0=w->cpu[0].memory_ops;s->memory1=w->cpu[1].memory_ops;s->history=s->journal->count;
    }
    if(s->retired>=149 || (s->retired>=141 && (!s->checkpoint || c ||
       w->cpu[c].r[15]!=p->checkpoint_pc+4*(s->retired-141))))return IVN_UNSUPPORTED;
    uint64_t own=w->cpu[c].steps,peer=w->cpu[c^1].steps;
    z=s->steps[c](w,c,s->arg);if(z!=IVN_OK)return z==IVN_DONE?IVN_INVALID:z;
    if(w->cpu[c].steps!=own+1 || w->cpu[c^1].steps!=peer || w->cpu[0].blocked ||
       w->cpu[0].halted || w->cpu[1].halted ||
       (w->cpu[1].blocked && (!w->port_pending.active || w->cpu[1].deadline<=s->origin+149)))return IVN_INVALID;
    ++s->retired;return IVN_OK;
}
IvnResult ivn_run_exmem_stage(IvnWorld* w,const IvnNativeStep steps[2],void* arg,IvnEventJournal* j,const IvnExmemStageCase* p) {
    unsigned key;IvnResult z=case_key(p,&key);(void)key;if(z!=IVN_OK)return z;
    if(!w || !steps || !steps[0] || !steps[1] || !p->before || !p->after || !p->before_history || !p->after_history ||
       p->checkpoint_pc>UINT32_MAX-32 || (p->checkpoint_pc&3) || p->stop_pc!=p->checkpoint_pc+32)return IVN_INVALID;
    z=ivn_journal_reserve(j,w,0);if(z!=IVN_OK)return z;
    z=ivn_journal_reserve(p->before_history,p->before,0);if(z!=IVN_OK)return z;
    z=ivn_journal_reserve(p->after_history,p->after,0);if(z!=IVN_OK)return z;
    if(!copyable(w) || !copyable(p->before) || !copyable(p->after) ||
       !separate(w,j,p->before,p->before_history) || !separate(w,j,p->after,p->after_history) ||
       touches(p,sizeof(*p),w,j) || w->exmem.profile || w->port_pending.active ||
       w->now>UINT64_MAX-149 || w->turns>UINT64_MAX-149)return IVN_INVALID;
    /* Disabled model must be entirely zero, not an accidentally latent view. */
    if(w->exmem.local_timing[0] || w->exmem.local_timing[1] || w->exmem.shared || w->exmem.cartridge_idle)return IVN_INVALID;
    Stage s={steps,arg,j,p,w->now,w->turns,w->cpu[0].steps,w->cpu[1].steps,0,0,0,0,0};
    IvnNativeSegment segment={0,45,p->first,p->quantum,0,p->stop_pc};
    const IvnNativeStep callbacks[2]={stage_step,stage_step};
    z=ivn_run_segment_to_stop(w,callbacks,&s,&segment);if(z!=IVN_DONE)return z;
    if(s.retired!=149 || s.checkpoint!=1 || w->now!=s.origin+149 || w->turns!=s.turns+149 ||
       w->cpu[0].steps!=s.steps0+128 || w->cpu[1].steps!=s.steps1+21 ||
       w->cpu[0].memory_ops!=s.memory0+4 || w->cpu[1].memory_ops!=s.memory1 ||
       !w->port_pending.active || !w->cpu[1].blocked || w->cpu[1].deadline<=w->now)return IVN_INVALID;
    z=ivn_journal_drain(j,w);if(z!=IVN_OK)return z;
    if(j->count!=s.history+4)return IVN_INVALID;
    static const unsigned offset[4]={0,4,5,7};
    for(unsigned i=0;i<4;++i) {
        const IvnEvent* e=j->events+s.history+i;
        if(e->kind!=(uint32_t)(i==0 || i==2?IVN_IO_READ:IVN_IO_WRITE) || e->cpu ||
           e->pc!=p->checkpoint_pc+4*offset[i] || e->time!=s.origin+141+offset[i] ||
           e->a!=IVALICE_EXMEM_ADDRESS)return IVN_INVALID;
    }
    z=ivn_state_equal(w,j,p->after,p->after_history);return z==IVN_OK?IVN_DONE:z;
}
