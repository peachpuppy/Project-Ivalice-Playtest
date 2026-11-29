/* Project-owned fixed guard. Patterns reuse public status_route_contract.c and
 * checked-state APIs; no decoder,guest evaluator,site dispatch or third-party code. */
#include "ixg6_preflight_proposal.h"
#include <string.h>

typedef struct Resolved { const IvnRegion *region;uint32_t physical,offset;const uint8_t *host; } Resolved;
static int host_valid(const void* p,size_t count,size_t unit,size_t* size) {
    if(!unit || count>SIZE_MAX/unit)return 0;size_t n=count*unit;
    if(n && (!p || n>UINTPTR_MAX-(uintptr_t)p))return 0;if(size)*size=n;return 1;
}
static int host_overlap(const void* a,size_t n,const void* b,size_t m) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n>UINTPTR_MAX-x || m>UINTPTR_MAX-y || (n && m && x<y+m && y<x+n);
}
static int physical_overlap(uint32_t a,uint32_t n,uint32_t b,uint32_t m) {
    return (uint64_t)a<(uint64_t)b+m && (uint64_t)b<(uint64_t)a+n;
}
static IvnResult resolve(const IvnWorld* w,unsigned cpu,uint32_t address,uint32_t size,
                         unsigned permission,unsigned known,Resolved* out) {
    if(!size || (uint64_t)address+size>UINT64_C(0x100000000))return IVN_MEMORY;
    const IvnMap* map=NULL;
    for(size_t i=0;i<w->map_count;++i) {
        const IvnMap* m=w->maps+i;
        if(m->cpu==cpu && address>=m->guest && (uint64_t)address+size<=(uint64_t)m->guest+m->size) {
            if(map)return IVN_MEMORY;map=m;
        }
    }
    if(!map || (map->permissions&permission)!=permission)return IVN_MEMORY;
    uint32_t physical=map->physical+(address-map->guest);
    const IvnRegion* region=NULL;
    for(size_t i=0;i<w->region_count;++i)if(physical>=w->regions[i].physical &&
        (uint64_t)physical+size<=(uint64_t)w->regions[i].physical+w->regions[i].size) {
        if(region)return IVN_MEMORY;region=w->regions+i;
    }
    if(!region)return IVN_MEMORY;
    uint32_t offset=physical-region->physical;
    for(uint32_t i=0;i<size;++i) {
        unsigned p=region->permissions[offset+i],s=region->state[offset+i];
        if(p&~7u || (p&permission)!=permission || ((permission&IVN_W) && (p&IVN_X)) ||
           ((permission&IVN_X) && p!=(IVN_R|IVN_X)))return IVN_MEMORY;
        if(s>IVN_SCRATCH)return IVN_INVALID;
        if(known && s!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
    }
    *out=(Resolved){region,physical,offset,region->bytes+offset};return IVN_OK;
}
static IvnResult avoid(const Resolved* data,const Resolved* protected_span,uint32_t size) {
    return physical_overlap(data->physical,4,protected_span->physical,size) ||
        host_overlap(data->host,4,protected_span->host,size)?IVN_MEMORY:IVN_OK;
}
static uint32_t read_word(const uint8_t* p) {
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static IvnResult sealed_word(const IvnWorld* w,unsigned cpu,uint32_t pc,uint32_t word,const Resolved* data) {
    Resolved code;IvnResult z=resolve(w,cpu,pc,4,IVN_R|IVN_X,1,&code);if(z!=IVN_OK)return z;
    z=avoid(data,&code,4);if(z!=IVN_OK)return z;
    return read_word(code.host)==word?IVN_OK:IVN_MEMORY;
}
static int branch_word(uint32_t pc,uint32_t destination,uint32_t* word) {
    int64_t d=(int64_t)destination-((int64_t)pc+8);
    if(d%4 || d<INT64_C(-33554432) || d>INT64_C(33554428))return 0;
    *word=0xeb000000u|((uint32_t)(d/4)&0xffffffu);return 1;
}
static IvnResult shape(const Ixg6ProfileProposal* p) {
    if(p->version!=IXG6_PROFILE_VERSION || !p->compiled_cpu[0] || !p->compiled_cpu[1])return IVN_UNSUPPORTED;
    for(unsigned i=0;i<6;++i) {
        if((p->pc[i]&3u) || p->pc[i]>UINT32_MAX-8u || !p->function[i])return IVN_UNSUPPORTED;
        for(unsigned j=0;j<i;++j)if(p->pc[i]==p->pc[j])return IVN_UNSUPPORTED;
        if(i && i!=4 && p->pc[i]!=p->pc[i-1]+4u)return IVN_UNSUPPORTED;
        if(p->pc[i]==p->pc[3]+4u)return IVN_UNSUPPORTED;
    }
    if((p->peer_pc&1u) || p->peer_pc>UINT32_MAX-4u)return IVN_UNSUPPORTED;
    uint32_t word;return branch_word(p->pc[3],p->pc[4],&word)?IVN_OK:IVN_UNSUPPORTED;
}
static IvnArmSite expected_site(const Ixg6ProfileProposal* p,unsigned i) {
    static const uint32_t words[6]={0xe1a05000,0xe1a00009,0xe1a01008,0,0xe1010090,0xe12fff1e};
    static const uint32_t reads[6]={1,0x200,0x100,0x2000,3,0x6000};
    static const uint32_t writes[6]={0x20,1,2,0x4000,1,0};
    static const uint32_t kinds[6]={IVNA_DATA,IVNA_DATA,IVNA_DATA,IVNA_CALL,IVNA_EXCHANGE,IVNA_RETURN};
    IvnArmSite site={p->pc[i],words[i],reads[i],writes[i],0,kinds[i],0,p->function[i],0};
    if(i==3)branch_word(p->pc[3],p->pc[4],&site.word);return site;
}
static int target_equal(const IvnTarget* a,const IvnTarget* b) {
    return a->cpu==b->cpu && a->pc==b->pc && a->thumb==b->thumb && a->mode==b->mode;
}
static unsigned matches(const IvnWorld* w,const IvnTarget* t) {
    unsigned n=0;for(size_t i=0;i<w->target_count;++i)n+=(unsigned)target_equal(t,w->targets+i);return n;
}
static int route_target(const Ixg6ProfileProposal* p,const IvnTarget* t) {
    if(t->mode!=31)return 0;
    if(t->cpu==1 && t->thumb==1)return t->pc==p->peer_pc || t->pc==p->peer_pc+2;
    if(t->cpu || t->thumb)return 0;
    for(unsigned i=0;i<6;++i)if(t->pc==p->pc[i])return 1;return t->pc==p->pc[3]+4;
}
static IvnResult target_union(const IvnWorld* w,const Ixg6ProfileProposal* p,const Ixg6OriginTargetsProposal* origin) {
    for(unsigned i=0;i<9;++i) {
        IvnTarget t={0,i<6?p->pc[i]:p->pc[3]+4,0,31};
        if(i>=7)t=(IvnTarget){1,p->peer_pc+2u*(i-7u),1,31};
        if(matches(w,&t)!=1)return IVN_UNSUPPORTED;
    }
    for(size_t i=0;i<origin->count;++i) {
        const IvnTarget* t=origin->targets+i;
        if(t->cpu>1 || t->thumb>1 || (t->mode!=31 && t->mode!=18 && t->mode!=19) ||
           (t->pc&(t->thumb?1u:3u)) || matches(w,t)!=1)return IVN_UNSUPPORTED;
        for(size_t j=0;j<i;++j)if(target_equal(t,origin->targets+j))return IVN_INVALID;
    }
    for(size_t i=0;i<w->target_count;++i) {
        unsigned accepted=(unsigned)route_target(p,w->targets+i);
        for(size_t j=0;j<origin->count;++j)accepted|=(unsigned)target_equal(w->targets+i,origin->targets+j);
        if(!accepted)return IVN_UNSUPPORTED;
    }
    return IVN_OK;
}
static IvnResult independent(const void* p,size_t n,const IvnStateCopy* a,const Resolved* data,const void* witness) {
    if(!host_valid(p,n,1,NULL) || !n)return IVN_INVALID;
    IvnResult z=ivn_state_storage_separate(p,n,&a->world,&a->journal);if(z!=IVN_OK)return z;
    if(host_overlap(p,n,a,sizeof(*a)) || host_overlap(p,n,data->host,4) ||
       (witness && host_overlap(p,n,witness,sizeof(Ixg6InputWitnessProposal))))return IVN_INVALID;
    return IVN_OK;
}
static IvnResult actual_storage(const IvnStateCopy* a,const Resolved* data,const void* witness) {
    size_t n;
#define METADATA(pointer,count,type) do { \
    if(!host_valid((pointer),(count),sizeof(type),&n))return IVN_INVALID; \
    if(host_overlap(data->host,4,(pointer),n) || host_overlap(witness,sizeof(Ixg6InputWitnessProposal),(pointer),n))return IVN_MEMORY; \
} while(0)
    METADATA(a,1,IvnStateCopy);METADATA(a->regions,a->count,IvnRegion);
    METADATA(a->maps,a->map_count,IvnMap);METADATA(a->targets,a->target_count,IvnTarget);
    METADATA(a->events,a->journal_capacity,IvnEvent);METADATA(a->allocations,a->count*3u,uint8_t*);METADATA(a->sizes,a->count,uint32_t);
    for(size_t i=0;i<a->count;++i) {
        const IvnRegion* r=a->regions+i;
        METADATA(r->state,r->size,uint8_t);METADATA(r->permissions,r->size,uint8_t);
        if(r!=data->region && host_overlap(data->host,4,r->bytes,r->size))return IVN_MEMORY;
        if(host_overlap(witness,sizeof(Ixg6InputWitnessProposal),r->bytes,r->size))return IVN_MEMORY;
        const uint8_t* views[3]={r->bytes,r->state,r->permissions};
        for(unsigned k=0;k<3;++k) {
            uintptr_t base=(uintptr_t)a->allocations[i*3u+k],view=(uintptr_t)views[k];
            if(view<base)return IVN_INVALID;size_t guard=(size_t)(view-base);
            if(!guard || r->size>SIZE_MAX-guard || !host_valid((const void*)base,guard,1,NULL) ||
               !host_valid(views[k]+r->size,guard,1,NULL))return IVN_INVALID;
            if(host_overlap(data->host,4,(const void*)base,guard) || host_overlap(data->host,4,views[k]+r->size,guard) ||
               host_overlap(witness,sizeof(Ixg6InputWitnessProposal),(const void*)base,guard) ||
               host_overlap(witness,sizeof(Ixg6InputWitnessProposal),views[k]+r->size,guard))return IVN_MEMORY;
        }
    }
#undef METADATA
    return IVN_OK;
}
static int covered(const Ixg6ProtectionProposal* protection,enum Ixg6StorageRoleProposal role,const void* p,size_t size) {
    if(!size)return 1;if(!host_valid(p,size,1,NULL))return 0;
    uintptr_t address=(uintptr_t)p;
    for(size_t i=0;i<protection->count;++i) {
        const Ixg6ProtectedExtentProposal* e=protection->extents+i;uintptr_t base=(uintptr_t)e->base;
        if(e->role==role && address>=base && address-base<=e->size && size<=e->size-(address-base))return 1;
    }
    return 0;
}
static IvnResult expected_storage(const IvnStateCopy* a,const Ixg6ProtectionProposal* protection) {
    const IvnWorld* e=protection->plan->after;const IvnEventJournal* j=protection->plan->after_history;size_t size;
    if(!e || !j || !covered(protection,IXG6_EXPECTED_RESERVED_STORAGE,e,sizeof(*e)) ||
       !covered(protection,IXG6_EXPECTED_RESERVED_STORAGE,j,sizeof(*j)))return IVN_INVALID;
    IvnResult z=ivn_state_separate(&a->world,&a->journal,e,j);if(z!=IVN_OK)return z;
#define COVER(pointer,count,type) do { \
    if(!host_valid((pointer),(count),sizeof(type),&size) || !covered(protection,IXG6_EXPECTED_RESERVED_STORAGE,(pointer),size))return IVN_INVALID; \
} while(0)
    COVER(e->regions,e->region_count,IvnRegion);COVER(e->maps,e->map_count,IvnMap);COVER(e->targets,e->target_count,IvnTarget);
    COVER(j->events,j->capacity,IvnEvent);
    for(size_t i=0;i<e->region_count;++i) {
        COVER(e->regions[i].bytes,e->regions[i].size,uint8_t);COVER(e->regions[i].state,e->regions[i].size,uint8_t);
        COVER(e->regions[i].permissions,e->regions[i].size,uint8_t);
    }
#undef COVER
    return IVN_OK;
}
static IvnResult stack_suffix(const IvnWorld* w,unsigned cpu,uint32_t low,uint32_t high,const Resolved* data) {
    uint64_t cursor=low;
    while(cursor<high) {
        const IvnMap* map=NULL;
        for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==cpu && cursor>=w->maps[i].guest &&
            cursor<(uint64_t)w->maps[i].guest+w->maps[i].size) {if(map)return IVN_MEMORY;map=w->maps+i;}
        if(!map)return IVN_MEMORY;uint64_t end=(uint64_t)map->guest+map->size;if(end>high)end=high;
        Resolved part;IvnResult z=resolve(w,cpu,(uint32_t)cursor,(uint32_t)(end-cursor),0,0,&part);if(z!=IVN_OK)return z;
        z=avoid(data,&part,(uint32_t)(end-cursor));if(z!=IVN_OK)return z;cursor=end;
    }
    return IVN_OK;
}
static IvnResult live_stacks(const IvnWorld* w,const Resolved* data) {
    for(unsigned cpu=0;cpu<2;++cpu) {
        const IvaliceNativeCpuContext* c=w->cpu+cpu;
        unsigned mode=c->cpsr&31u,active=mode==31?0u:mode==18?1u:2u;
        for(unsigned bank=0;bank<3;++bank) {
            const IvnBank* b=c->banks+bank;uint32_t sp;
            if(bank!=active && b->low==0 && b->high==4 && !b->known && !b->spsr_known)continue;
            if(bank==active) {if(!(c->known&0x2000u))return IVN_UNKNOWN_VALUE;sp=c->r[13];}
            else {if(!(b->known&1u))return IVN_UNKNOWN_VALUE;sp=b->sp;}
            if((sp&3u) || sp<b->low || sp>b->high)return IVN_MEMORY;
            IvnResult z=stack_suffix(w,cpu,sp,b->high,data);if(z!=IVN_OK)return z;
        }
        const IvnBank* b=c->banks+active;
        for(unsigned i=0;i<c->depth;++i)if(c->frames[i].cpu!=cpu || c->frames[i].mode!=31 ||
            (c->frames[i].sp&3u) || c->frames[i].sp<c->r[13] || c->frames[i].sp>b->high)return IVN_RETURN;
    }
    return IVN_OK;
}
IvnResult ixg6_preflight_capture_proposed(const IvnStateCopy* a,const IvnArmBridge* bridge,
    const Ixg6ProfileProposal* profile,const Ixg6OriginTargetsProposal* origin,
    const Ixg6ProtectionProposal* protection,Ixg6InputWitnessProposal* witness) {
    if(!a || !bridge || !profile || !origin || !protection || !witness ||
       !host_valid(witness,1,sizeof(*witness),NULL))return IVN_INVALID;
    IvnResult z=ivn_journal_reserve(&a->journal,&a->world,2);if(z!=IVN_OK)return z;
    if(!host_valid(a->allocations,a->count,3u*sizeof(*a->allocations),NULL) ||
       !host_valid(a->sizes,a->count,sizeof(*a->sizes),NULL))return IVN_INVALID;
    z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    const IvnWorld* w=&a->world;const IvaliceNativeCpuContext* cpu=w->cpu;
    if(a->journal.capacity!=512 || w->event_limit!=IVN_MAX_EVENTS ||
       (cpu->cpsr&63u)!=31 || !(cpu->cpsr&128u) || cpu->blocked || cpu->halted || cpu->deadline ||
       w->event_count || w->ipc.master_enable[0] || w->ipc.master_enable[1] ||
       !w->cpu[1].blocked || !w->port_pending.active || !w->port_delay.version)return IVN_UNSUPPORTED;
    if((cpu->known&0xa301u)!=0xa301u)return IVN_UNKNOWN_VALUE;
    if(cpu->depth!=5 || cpu->frame_limit<6 || cpu->step_limit-cpu->steps<6 || cpu->memory_limit-cpu->memory_ops<2 ||
       w->time_limit-w->now<6 || w->turn_limit-w->turns<6 || w->cpu[1].deadline<=w->now ||
       w->cpu[1].deadline-w->now<=6)return IVN_LIMIT;
    uint32_t address=cpu->r[8];if((address&3u) || address>UINT32_MAX-3u)return IVN_MEMORY;
    if(address>=0x04000000u && address<0x05000000u)return IVN_UNSUPPORTED;
    Resolved data;z=resolve(w,0,address,4,IVN_R|IVN_W,1,&data);if(z!=IVN_OK)return z;
    z=actual_storage(a,&data,witness);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(witness,sizeof(*witness),w,&a->journal);if(z!=IVN_OK)return z;
#define META(pointer,bytes) do { z=independent((pointer),(bytes),a,&data,witness);if(z!=IVN_OK)return z; } while(0)
    META(profile,sizeof(*profile));META(bridge,sizeof(*bridge));META(origin,sizeof(*origin));META(protection,sizeof(*protection));
    if(host_overlap(profile,sizeof(*profile),bridge,sizeof(*bridge)))return IVN_INVALID;
    z=shape(profile);if(z!=IVN_OK)return z;
    if(bridge->world!=w || cpu->r[15]!=profile->pc[0] || bridge->bank[0].cpu || bridge->bank[1].cpu!=1 ||
       bridge->bank[0].compiled_cpu!=profile->compiled_cpu[0] || bridge->bank[1].compiled_cpu!=profile->compiled_cpu[1] ||
       bridge->bank[0].site_count!=7 || bridge->bank[0].edge_count!=6 || bridge->bank[1].site_count || bridge->bank[1].edge_count ||
       profile->compiled_cpu[0]()!=0 || profile->compiled_cpu[1]()!=1)return IVN_UNSUPPORTED;
    META(bridge->bank[0].sites,7*sizeof(IvnArmSite));META(bridge->bank[0].edges,6*sizeof(IvnArmEdge));
    size_t extent_size,origin_size;
    if(!host_valid(origin->targets,origin->count,sizeof(IvnTarget),&origin_size) ||
       !host_valid(protection->extents,protection->count,sizeof(*protection->extents),&extent_size) || !protection->count)return IVN_INVALID;
    if(origin_size)META(origin->targets,origin_size);META(protection->extents,extent_size);
    META(protection->plan,sizeof(*protection->plan));
    for(size_t i=0;i<protection->count;++i) {
        const Ixg6ProtectedExtentProposal* e=protection->extents+i;
        if(e->role<IXG6_PLAN_STORAGE || e->role>IXG6_OTHER_BOUND_STORAGE)return IVN_INVALID;
        META(e->base,e->size);
    }
    const IvnContinuationPlan* plan=protection->plan;
    if(!covered(protection,IXG6_PLAN_STORAGE,plan,sizeof(*plan)) || plan->version!=1 || plan->count!=6 ||
       plan->entry_pc!=profile->pc[0] || plan->stop_pc!=profile->pc[3]+4 || plan->stop_word!=profile->stop_word ||
       !plan->span_count || plan->span_count>16 || plan->max_steps<6 || plan->max_steps>64 ||
       plan->max_ticks<6 || plan->max_ticks>64 || plan->max_turns<6 || plan->max_turns>64 ||
       plan->max_data<2 || plan->max_data>32 || plan->max_events<2 || plan->max_events>8)return IVN_INVALID;
    META(plan->path,6*sizeof(*plan->path));
    size_t span_size;if(!host_valid(plan->spans,plan->span_count,sizeof(*plan->spans),&span_size))return IVN_INVALID;
    META(plan->spans,span_size);
    if(!covered(protection,IXG6_PLAN_STORAGE,plan->path,6*sizeof(*plan->path)) ||
       !covered(protection,IXG6_PLAN_STORAGE,plan->spans,span_size))return IVN_INVALID;
    z=expected_storage(a,protection);if(z!=IVN_OK)return z;
    z=target_union(w,profile,origin);if(z!=IVN_OK)return z;
    for(size_t i=0;i<origin->count;++i) {
        const IvnTarget* t=origin->targets+i;Resolved code;uint32_t size=t->thumb?2u:4u;
        z=resolve(w,t->cpu,t->pc,size,IVN_R|IVN_X,1,&code);if(z!=IVN_OK)return z;
        z=avoid(&data,&code,size);if(z!=IVN_OK)return z;
    }
    const IvaliceNativeCpuContext* peer=w->cpu+1;const IvnPortDelayPending* pending=&w->port_pending;
    /* CPU1 remains held,with its exact source-bound saved control. Its I/F
     * masks need not match CPU0's IRQ-masked System/ARM execution context. */
    if((peer->cpsr&63u)!=63u || peer->r[15]!=profile->peer_pc ||
       w->port_delay.pc!=profile->peer_pc || peer->continuation!=profile->peer_pc+2 ||
       (peer->known&0xe000u)!=0xe000u || peer->depth!=pending->depth || peer->r[13]!=pending->sp ||
       peer->r[14]!=pending->lr || (peer->cpsr&255u)!=pending->control ||
       memcmp(peer->frames,pending->frames,peer->depth*sizeof(IvnFrame)))return IVN_RETURN;
    z=live_stacks(w,&data);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<6;++i) {
        IvnArmSite e=expected_site(profile,i);const IvnArmSite* s=bridge->bank[0].sites+i;
        uint32_t next=i==5?profile->pc[3]+4:profile->pc[i+1];
        if(s->pc!=e.pc || s->word!=e.word || s->reads!=e.reads || s->writes!=e.writes || s->kind!=e.kind ||
           s->flags_required || s->register_list || s->thumb || s->fn!=e.fn || bridge->bank[0].edges[i].from!=s->pc ||
           bridge->bank[0].edges[i].to!=next || plan->path[i].pc!=e.pc || plan->path[i].word!=e.word ||
           plan->path[i].data_ops!=(i==4?2u:0u) || plan->path[i].events!=((i==3 || i==5)?1u:0u))return IVN_UNSUPPORTED;
        z=sealed_word(w,0,e.pc,e.word,&data);if(z!=IVN_OK)return z;
    }
    const IvnArmSite* stop=bridge->bank[0].sites+6;
    if(stop->pc!=profile->pc[3]+4 || stop->word!=profile->stop_word || stop->fn || stop->kind!=IVNA_DATA ||
       stop->reads || stop->writes || stop->flags_required || stop->register_list || stop->thumb)return IVN_UNSUPPORTED;
    z=sealed_word(w,0,stop->pc,stop->word,&data);if(z!=IVN_OK)return z;
    z=sealed_word(w,1,profile->peer_pc,0x4770df03,&data);if(z!=IVN_OK)return z;
    unsigned writable=0;
    for(size_t i=0;i<plan->span_count;++i) {
        const IvnContinuationSpan* s=plan->spans+i;Resolved other;
        if(!s->size || s->size>256 || !s->permissions || (s->permissions&~7u) || s->require_known>1)return IVN_INVALID;
        z=resolve(w,0,s->address,s->size,s->permissions,s->require_known,&other);if(z!=IVN_OK)return z;
        if(s->permissions&IVN_W) {
            if(++writable!=1 || s->address!=address || s->size!=4 || s->permissions!=(IVN_R|IVN_W) ||
               s->require_known!=1 || other.host!=data.host || other.physical!=data.physical)return IVN_UNSUPPORTED;
        } else {z=avoid(&data,&other,s->size);if(z!=IVN_OK)return z;}
    }
    if(writable!=1)return IVN_UNSUPPORTED;
#undef META
    /* The ONLY semantic load of old W. All rejection checks precede this load. */
    Ixg6InputWitnessProposal captured={address,data.physical,read_word(data.host),cpu->r[9],cpu->r[0]};
    memcpy(witness,&captured,sizeof(captured));return IVN_OK;
}
