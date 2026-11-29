#include "ivalice_native_continuation.h"
#include <string.h>

typedef struct Continuation {
    IvnNativeStep step;void* arg;IvnEventJournal* journal;const IvnContinuationPlan* plan;
    const IvnStateCopy* origin;size_t cursor;
} Continuation;
static int intersects(uint32_t a,uint32_t n,uint32_t b,uint32_t m) {
    return (uint64_t)a<b+(uint64_t)m && (uint64_t)b<a+(uint64_t)n;
}
static IvnResult span(const IvnWorld* w,uint32_t address,uint32_t size,unsigned permissions,unsigned known,uint32_t* physical) {
    if(!size || size>256 || (uint64_t)address+size>UINT64_C(0x100000000) || !permissions || permissions&~7u || known>1)return IVN_INVALID;
    const IvnMap* map=NULL;
    for(size_t i=0;i<w->map_count;++i)if(!w->maps[i].cpu && address>=w->maps[i].guest &&
        (uint64_t)address+size<=(uint64_t)w->maps[i].guest+w->maps[i].size) {
        if(map)return IVN_MEMORY;map=w->maps+i;
    }
    if(!map || (map->permissions&permissions)!=permissions)return IVN_MEMORY;
    *physical=map->physical+address-map->guest;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=w->regions+i;
        if(*physical<r->physical || (uint64_t)*physical+size>(uint64_t)r->physical+r->size)continue;
        unsigned offset=*physical-r->physical;
        for(unsigned j=0;j<size;++j) {
            unsigned p=r->permissions[offset+j];
            if(p&~7u || (p&permissions)!=permissions || ((permissions&IVN_W) && (p&IVN_X)))return IVN_MEMORY;
            if(known && r->state[offset+j]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
        }
        return IVN_OK;
    }
    return IVN_MEMORY;
}
static IvnResult fixed(const IvnWorld* w,const Continuation* s) {
    const IvnWorld* o=&s->origin->world;
    if(!ivn_cpu_state_equal(w->cpu+1,o->cpu+1) || memcmp(&w->ipc,&o->ipc,sizeof(w->ipc)) ||
       memcmp(&w->exmem,&o->exmem,sizeof(w->exmem)) || memcmp(&w->delay,&o->delay,sizeof(w->delay)) ||
       memcmp(&w->port_delay,&o->port_delay,sizeof(w->port_delay)) ||
       memcmp(&w->port_pending,&o->port_pending,sizeof(w->port_pending)) ||
       w->time_limit!=o->time_limit || w->turn_limit!=o->turn_limit || w->event_limit!=o->event_limit ||
       w->cpu[0].step_limit!=o->cpu[0].step_limit || w->cpu[0].memory_limit!=o->cpu[0].memory_limit ||
       s->journal->capacity!=s->origin->journal.capacity || w->cpu[0].blocked || w->cpu[0].halted ||
       w->cpu[0].deadline || w->cpu[0].delay_used!=o->cpu[0].delay_used ||
       w->cpu[0].delay_limit!=o->cpu[0].delay_limit || (w->cpu[0].cpsr&255u)!=0xdfu)return IVN_INVALID;
    return IVN_OK;
}
static int pending_consistent(const IvnWorld* w) {
    const IvaliceNativeCpuContext* c=w->cpu+1;const IvnPortDelayPending* p=&w->port_pending;
    return p->active && p->depth<=IVN_MAX_FRAMES && c->depth==p->depth &&
        (c->known&0xe000u)==0xe000u && c->r[15]==w->port_delay.pc &&
        c->continuation==w->port_delay.pc+2 && c->r[13]==p->sp && c->r[14]==p->lr &&
        (c->cpsr&255u)==p->control && !memcmp(c->frames,p->frames,p->depth*sizeof(IvnFrame));
}
static IvnResult continuation_step(IvnWorld* w,unsigned c,void* arg) {
    Continuation* s=arg;const IvnContinuationPlan* p=s->plan;
    IvnResult z=fixed(w,s);if(z!=IVN_OK)return z;
    if(c || s->cursor>=p->count || w->cpu[0].r[15]!=p->path[s->cursor].pc)return IVN_UNSUPPORTED;
    const IvnContinuationStep* d=p->path+s->cursor;
    uint64_t n=w->cpu[0].steps-s->origin->world.cpu[0].steps;
    uint64_t m=w->cpu[0].memory_ops-s->origin->world.cpu[0].memory_ops;
    if(n>=p->max_steps || w->now-s->origin->world.now>=p->max_ticks ||
       w->turns-s->origin->world.turns>=p->max_turns || m>p->max_data || d->data_ops>p->max_data-m ||
       d->data_ops>w->cpu[0].memory_limit-w->cpu[0].memory_ops ||
       s->journal->count-s->origin->journal.count>p->max_events ||
       d->events>p->max_events-(s->journal->count-s->origin->journal.count))return IVN_LIMIT;
    z=ivn_journal_reserve(s->journal,w,d->events);if(z!=IVN_OK)return z;
    z=ivn_check_instruction(w,0,d->pc,4,d->word);if(z!=IVN_OK)return z;
    uint64_t before=w->cpu[0].memory_ops;size_t history=s->journal->count;
    z=s->step(w,0,s->arg);if(z!=IVN_OK)return z==IVN_DONE?IVN_INVALID:z;
    if(w->cpu[0].memory_ops!=before+d->data_ops || w->event_count!=d->events)return IVN_INVALID;
    for(unsigned i=0;i<w->event_count;++i)if(w->events[i].cpu ||
        (w->events[i].kind!=IVN_CALL && w->events[i].kind!=IVN_TAIL && w->events[i].kind!=IVN_RETURNED))return IVN_UNSUPPORTED;
    z=fixed(w,s);if(z!=IVN_OK)return z;
    z=ivn_journal_drain(s->journal,w);if(z!=IVN_OK)return z;
    if(s->journal->count!=history+d->events)return IVN_INVALID;
    ++s->cursor;return IVN_OK;
}
IvnResult ivn_run_continuation(IvnWorld* w,IvnNativeStep step,void* arg,IvnEventJournal* j,const IvnContinuationPlan* p) {
    if(!w || !step || !p)return IVN_INVALID;
    /* Reject the header before reading it, then bound and protect whole tables
     * before any element traversal. Checked guest/observer writes cannot change
     * these live dispatch bounds. No metadata is copied into execution state. */
    IvnResult z=ivn_state_storage_separate(p,sizeof(*p),w,j);if(z!=IVN_OK)return z;
    if(p->version!=1 || !p->path || !p->count || p->count>64 ||
       !p->spans || !p->span_count || p->span_count>16 || !p->after || !p->after_history ||
       !p->max_steps || p->max_steps>64 || !p->max_ticks || p->max_ticks>64 ||
       !p->max_turns || p->max_turns>64 || p->max_data>32 || p->max_events>8 ||
       (p->entry_pc|p->stop_pc)&3u || p->entry_pc==p->stop_pc ||
       p->count>SIZE_MAX/sizeof(*p->path) || p->span_count>SIZE_MAX/sizeof(*p->spans))return IVN_INVALID;
    z=ivn_state_storage_separate(p->path,p->count*sizeof(*p->path),w,j);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->spans,p->span_count*sizeof(*p->spans),w,j);if(z!=IVN_OK)return z;
    if(p->path[0].pc!=p->entry_pc)return IVN_INVALID;
    z=ivn_state_separate(w,j,p->after,p->after_history);if(z!=IVN_OK)return z;
    if(w->event_count || j->capacity!=512 || w->event_limit!=IVN_MAX_EVENTS ||
       w->cpu[0].r[15]!=p->entry_pc || !(w->cpu[0].known&0x8000u) ||
       w->cpu[0].blocked || w->cpu[0].halted || (w->cpu[0].cpsr&255u)!=0xdfu ||
       !w->cpu[1].blocked || !pending_consistent(w) || w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
    uint32_t data=0,events=0;
    for(size_t i=0;i<p->count;++i) {
        const IvnContinuationStep* d=p->path+i;
        if((d->pc&3u) || d->pc==p->stop_pc || d->data_ops>6 || d->events>1)return IVN_INVALID;
        data+=d->data_ops;events+=d->events;
        z=ivn_check_instruction(w,0,d->pc,4,d->word);if(z!=IVN_OK)return z;
    }
    if(p->count>p->max_steps || p->count>p->max_ticks || p->count>p->max_turns || data>p->max_data || events>p->max_events ||
       p->count>w->cpu[0].step_limit-w->cpu[0].steps || data>w->cpu[0].memory_limit-w->cpu[0].memory_ops ||
       p->count>w->time_limit-w->now || p->count>w->turn_limit-w->turns)return IVN_LIMIT;
    if(w->cpu[1].deadline<=w->now || p->count>=w->cpu[1].deadline-w->now)return IVN_UNSUPPORTED;
    z=ivn_journal_reserve(j,w,events);if(z!=IVN_OK)return z;
    z=ivn_check_instruction(w,0,p->stop_pc,4,p->stop_word);if(z!=IVN_OK)return z;
    for(size_t i=0;i<p->span_count;++i) {
        const IvnContinuationSpan* a=p->spans+i;uint32_t physical;
        z=span(w,a->address,a->size,a->permissions,a->require_known,&physical);if(z!=IVN_OK)return z;
        if(a->permissions&IVN_W) {
            for(size_t k=0;k<=p->count;++k) {
                uint32_t code;z=span(w,k==p->count?p->stop_pc:p->path[k].pc,4,IVN_R,1,&code);if(z!=IVN_OK)return z;
                if(intersects(physical,a->size,code,4))return IVN_MEMORY;
            }
            for(size_t k=0;k<p->span_count;++k) {
                if(k==i)continue;
                uint32_t other;const IvnContinuationSpan* b=p->spans+k;
                z=span(w,b->address,b->size,b->permissions,b->require_known,&other);if(z!=IVN_OK)return z;
                if(intersects(physical,a->size,other,b->size))return IVN_MEMORY;
            }
        }
    }
    IvnStateCopy origin={0};z=ivn_state_copy(&origin,w,j);if(z!=IVN_OK)return z;
    Continuation s={step,arg,j,p,&origin,0};z=fixed(w,&s);
    const IvnNativeStep steps[2]={continuation_step,continuation_step};
    if(z==IVN_OK)z=ivn_run_counted_to_stop(w,steps,&s,0,p->stop_pc);
    if(z==IVN_DONE) {
        z=fixed(w,&s);
        if(z==IVN_OK && (s.cursor!=p->count || w->now!=origin.world.now+p->count ||
           w->turns!=origin.world.turns+p->count || w->cpu[0].steps!=origin.world.cpu[0].steps+p->count ||
           w->cpu[0].memory_ops!=origin.world.cpu[0].memory_ops+data || j->count!=origin.journal.count+events))z=IVN_INVALID;
        if(z==IVN_OK)z=ivn_state_equal(w,j,p->after,p->after_history);
        if(z==IVN_OK)z=ivn_state_guards(&origin);
        if(z==IVN_OK)z=IVN_DONE;
    }
    ivn_state_release(&origin);return z;
}
