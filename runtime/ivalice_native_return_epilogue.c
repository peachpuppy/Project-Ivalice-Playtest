#include "ivalice_native_return_epilogue.h"
#include "ivalice_native_return_epilogue_abi.h"
#include "ivalice_native_checked_bus.h"
#include "ivalice_native_schedule.h"
#include <stdlib.h>
#include <string.h>

/* Opaque, scoped owner: only produce_input can publish one. Expected owners are
 * never input. Input/reference and actual/expected output lifetimes are distinct. */
struct IvnReturnEpilogueInput {
    const IvnReturnEpiloguePackage *package;
    IvnPostClassificationInput predecessor;
    IvnStateCopy input,reference,actual,expected;
    IvnArmBridge input_bridge,reference_bridge,bridge,expected_bridge;
    unsigned phase;
    /* 0 actual234, 1 dispatched/terminal, 2 fully verified. */
};
typedef struct StackInput {uint32_t word[8],known,opaque,sp;
} StackInput;
static IvnResult output_storage(const void *,size_t,const IvnReturnEpilogueInput *,
                                const IvnReturnEpiloguePackage *);

static IvnResult guards(const IvnStateCopy *s)
{
    if(!s || s->count>1024 || s->map_count>8192 || s->target_count>65536 ||
       s->journal.capacity!=s->journal_capacity || s->journal_capacity>65536 ||
       s->journal_capacity>SIZE_MAX/sizeof(IvnEvent))return IVN_INVALID;
    return ivn_state_guards(s);
}
static IvnResult clone(IvnStateCopy *a,const IvnStateCopy *b)
{
    IvnResult z=guards(b);
    if(z!=IVN_OK)return z;
    z=ivn_state_copy(a,&b->world,&b->journal);
    if(z==IVN_OK){
        memcpy(a->events,b->events,b->journal_capacity*sizeof(IvnEvent));
        memcpy(a->world.events,b->world.events,sizeof(a->world.events));
        memcpy(a->world.cpu,b->world.cpu,sizeof(a->world.cpu));
    }
    return z;
}
static IvnResult equal(const IvnStateCopy *a,const IvnStateCopy *b)
{
    IvnResult z=guards(a);
    if(z!=IVN_OK)return z;
    z=guards(b);
    if(z!=IVN_OK)return z;
    z=ivn_state_equal(&a->world,&a->journal,&b->world,&b->journal);
    if(z==IVN_OK && (a->journal_capacity!=b->journal_capacity ||
       memcmp(a->events,b->events,a->journal_capacity*sizeof(IvnEvent)) ||
       memcmp(a->world.events,b->world.events,sizeof(a->world.events)) ||
       memcmp(a->world.cpu,b->world.cpu,sizeof(a->world.cpu))))return IVN_INVALID;
    return z;
}
static int event_equal(const IvnEvent *a,const IvnEvent *b)
{
    return a->kind==b->kind && a->cpu==b->cpu && a->pc==b->pc &&
        a->a==b->a && a->b==b->b && a->time==b->time;
}
/* Newly emitted events have no padding contract. Every untouched event byte,
 * including unused slots, still belongs to the retained input history. */
static IvnResult endpoint_equal(const IvnStateCopy *a,const IvnStateCopy *b,
                                const IvnStateCopy *input)
{
    IvnResult z=guards(a);
    if(z!=IVN_OK)return z;
    z=guards(b);
    if(z!=IVN_OK)return z;
    z=guards(input);
    if(z!=IVN_OK)return z;
    size_t n=input->journal.count,cap=input->journal_capacity;
    if(n>=cap || a->journal.count!=n+1 || b->journal.count!=n+1 ||
       a->journal_capacity!=cap || b->journal_capacity!=cap ||
       a->world.event_count || b->world.event_count)return IVN_INVALID;
    z=ivn_state_equal(&a->world,&a->journal,&b->world,&b->journal);
    if(z!=IVN_OK || memcmp(a->world.cpu,b->world.cpu,sizeof(a->world.cpu)) ||
       !event_equal(a->events+n,b->events+n) ||
       !event_equal(a->world.events,b->world.events))return IVN_INVALID;
    const IvnStateCopy *outputs[2]={a,b};
    for(unsigned i=0;i<2;++i){
        const IvnStateCopy *s=outputs[i];
        if(memcmp(s->events,input->events,n*sizeof(IvnEvent)) ||
           memcmp(s->events+n+1,input->events+n+1,(cap-n-1)*sizeof(IvnEvent)) ||
           memcmp(s->world.events+1,input->world.events+1,
                  sizeof(s->world.events)-sizeof(IvnEvent)))return IVN_INVALID;
    }
    return IVN_OK;
}
static int overlap(const void *a,size_t n,const void *b,size_t m)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return !a || !b || !n || !m || n>UINTPTR_MAX-x || m>UINTPTR_MAX-y || (x<y+m && y<x+n);
}
static IvnResult owner_storage(const void *out,size_t n,const IvnStateCopy *s)
{
    IvnResult z=guards(s);
    if(z!=IVN_OK)return z;
    if(overlap(out,n,s,sizeof(*s)) || overlap(out,n,s->allocations,s->count*3*sizeof(uint8_t*)) ||
       overlap(out,n,s->sizes,s->count*sizeof(uint32_t)))return IVN_INVALID;
    for(size_t i=0;i<s->count;++i){if(s->sizes[i]>64u*1024u*1024u)return IVN_LIMIT;
        for(unsigned k=0;k<3;++k)if(overlap(out,n,s->allocations[3*i+k],(size_t)s->sizes[i]+32u))return IVN_INVALID;
    }
    return ivn_state_storage_separate(out,n,&s->world,&s->journal);
}
static int bank_equal(const IvnArmBank *a,const IvnArmBank *b)
{return a->cpu==b->cpu && a->compiled_cpu==b->compiled_cpu && a->sites==b->sites &&
    a->site_count==b->site_count && a->edges==b->edges && a->edge_count==b->edge_count;
}
static int bridge_equal(const IvnArmBridge *a,const IvnArmBridge *b)
{
    if(!bank_equal(a->bank,b->bank) || !bank_equal(a->bank+1,b->bank+1))return 0;
#define SAME(f) if(a->f!=b->f)return 0
    SAME(reject);
    SAME(active);
    SAME(hooks);
    SAME(memory_index);
    SAME(opaque_restored);
    SAME(call_hooks);
    SAME(site);
    SAME(exchange_address);
    SAME(exchange_width);
    SAME(exchange_old);
    SAME(exchange_new);
    SAME(port_bank_sha256);
    SAME(port_site_sha256);
    SAME(port_pc_convention);
    for(unsigned i=0;i<2;++i){SAME(cycles[i]);
        SAME(compiled_instructions[i]);
        SAME(path_hash[i]);
        SAME(compiled_bank_sha256[i]);
        SAME(compiled_site_sha256[i]);
    }
#undef SAME
    return 1;
}
static int target_equal(const IvnTarget *a,const IvnTarget *b)
{return a->cpu==b->cpu && a->pc==b->pc && a->thumb==b->thumb && a->mode==b->mode;
}
static int contains(const IvnTarget *t,size_t n,uint32_t pc)
{IvnTarget v={0,pc,0,31};
    unsigned found=0;
    for(size_t i=0;i<n;++i)found+=(unsigned)target_equal(t+i,&v);
    return found==1;
}
static unsigned bits(uint32_t v)
{unsigned n=0;
    for(;v;v>>=1)n+=v&1u;
    return n;
}
static int physical_overlap(uint32_t a,uint32_t n,uint32_t b,uint32_t m)
{return (uint64_t)a<(uint64_t)b+m && (uint64_t)b<(uint64_t)a+n;
}
static IvnResult window(const IvnWorld *w,unsigned cpu,uint32_t addr,uint32_t size,
                        uint32_t *physical,IvnRegion **region,size_t *offset)
{
    const IvnMap *m=NULL;
    IvnRegion *r=NULL;
    if(!size || (uint64_t)addr+size>UINT64_C(0x100000000))return IVN_MEMORY;
    for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==cpu && addr>=w->maps[i].guest &&
       (uint64_t)addr+size<=(uint64_t)w->maps[i].guest+w->maps[i].size){if(m)return IVN_MEMORY;
        m=w->maps+i;
    }
    if(!m)return IVN_MEMORY;
    *physical=m->physical+addr-m->guest;
    for(size_t i=0;i<w->region_count;++i)if(*physical>=w->regions[i].physical &&
       (uint64_t)*physical+size<=(uint64_t)w->regions[i].physical+w->regions[i].size){if(r)return IVN_MEMORY;
        r=w->regions+i;
    }
    if(!r)return IVN_MEMORY;
    *region=r;
    *offset=*physical-r->physical;
    return IVN_OK;
}
typedef struct MetadataSpan {const void *base;
    size_t size;
} MetadataSpan;
static IvnResult metadata(const IvnReturnEpiloguePackage *p,MetadataSpan spans[32],unsigned *count)
{
    if(!p || !p->profile || !p->producer || !p->producer->profile || !p->producer->producer ||
       !p->producer->producer->profile || !p->producer->producer->producer_bank)return IVN_INVALID;
    const IvnPostClassificationPackage *old=p->producer;
    const IvnResultClassificationPackage *older=old->producer;
    if(!p->origin_targets || !p->origin_count || p->origin_count>65534 || !old->origin_targets ||
       !old->origin_count || old->origin_count>65536 || !older->origin_targets ||
       !older->origin_count || older->origin_count>65536)return IVN_INVALID;
    unsigned n=0;
#define ADD(base,length) do {if((length)!=0){if(!(base) || n>=32)return IVN_INVALID;spans[n++]=(MetadataSpan){(base),(length)};}}while(0)
    ADD(p,sizeof(*p));
    ADD(p->profile,sizeof(*p->profile));
    ADD(p->origin_targets,p->origin_count*sizeof(IvnTarget));
    ADD(old,sizeof(*old));
    ADD(old->profile,sizeof(*old->profile));
    ADD(old->origin_targets,old->origin_count*sizeof(IvnTarget));
    ADD(older,sizeof(*older));
    ADD(older->profile,sizeof(*older->profile));
    ADD(older->origin_targets,older->origin_count*sizeof(IvnTarget));
    ADD(older->producer_bank,2*sizeof(IvnArmBank));
    const IvnArmBank *groups[4]={p->bank,old->bank,older->bank,older->producer_bank};
    for(unsigned g=0;g<4;++g)for(unsigned c=0;c<2;++c){const IvnArmBank *b=groups[g]+c;
        if(b->site_count>65536 || b->edge_count>65536)return IVN_INVALID;
        ADD(b->sites,b->site_count*sizeof(IvnArmSite));
        ADD(b->edges,b->edge_count*sizeof(IvnArmEdge));
    }
#undef ADD
    *count=n;
    return IVN_OK;
}
static IvnResult package_storage(const IvnReturnEpiloguePackage *p,const IvnStateCopy *s)
{
    /* Header protection precedes table traversal. Pointers are trusted native
     * objects; representable/disjoint extents are checked, not OS ownership. */
    IvnResult z=owner_storage(p,sizeof(*p),s);
    if(z!=IVN_OK)return z;
    if(!p->profile || !p->producer)return IVN_INVALID;
    z=owner_storage(p->profile,sizeof(*p->profile),s);
    if(z!=IVN_OK)return z;
    z=owner_storage(p->producer,sizeof(*p->producer),s);
    if(z!=IVN_OK)return z;
    if(!p->producer->profile || !p->producer->producer)return IVN_INVALID;
    z=owner_storage(p->producer->profile,sizeof(*p->producer->profile),s);
    if(z!=IVN_OK)return z;
    z=owner_storage(p->producer->producer,sizeof(*p->producer->producer),s);
    if(z!=IVN_OK)return z;
    if(!p->producer->producer->profile || !p->producer->producer->producer_bank)return IVN_INVALID;
    z=owner_storage(p->producer->producer->profile,sizeof(*p->producer->producer->profile),s);
    if(z!=IVN_OK)return z;
    z=owner_storage(p->producer->producer->producer_bank,2*sizeof(IvnArmBank),s);
    if(z!=IVN_OK)return z;
    MetadataSpan spans[32];
    unsigned n=0;
    z=metadata(p,spans,&n);
    if(z!=IVN_OK)return z;
    for(unsigned i=0;i<n;++i){z=owner_storage(spans[i].base,spans[i].size,s);
        if(z!=IVN_OK)return z;
    }
    return IVN_OK;
}
static IvnResult origin_matches(const IvnReturnEpiloguePackage *p)
{
    const IvnPostClassificationPackage *old=p->producer;
    size_t count=old->origin_count;
    if(count>p->origin_count || p->origin_count-count>23)return IVN_INVALID;
    for(size_t i=0;i<count;++i)if(!target_equal(p->origin_targets+i,old->origin_targets+i))return IVN_INVALID;
    for(unsigned i=0;i<23;++i){uint32_t pc=i<21?old->profile->pc[i]:old->profile->stop[i-21];
        if(contains(p->origin_targets,count,pc))continue;
        IvnTarget next={0,pc,0,31};
        if(count>=p->origin_count || !target_equal(p->origin_targets+count,&next))return IVN_INVALID;
        ++count;
    }
    if(count!=p->origin_count)return IVN_INVALID;
    for(size_t i=0;i<count;++i)for(size_t k=0;k<i;++k)
        if(target_equal(p->origin_targets+i,p->origin_targets+k))return IVN_INVALID;
    return IVN_OK;
}
static IvnResult code(const IvnWorld *w,uint32_t pc,uint32_t word,unsigned exact_rx,uint32_t *physical)
{
    IvnResult z=ivn_check_instruction(w,0,pc,4,word);
    if(z!=IVN_OK)return z;
    IvnRegion *r;
    size_t off;
    z=window(w,0,pc,4,physical,&r,&off);
    if(z!=IVN_OK)return z;
    if(exact_rx)for(unsigned i=0;i<4;++i)if(r->permissions[off+i]!=(IVN_R|IVN_X))return IVN_MEMORY;
    return IVN_OK;
}
static IvnResult stack_input(const IvnStateCopy *a,const IvnReturnEpiloguePackage *p,StackInput *out)
{
    const IvnWorld *w=&a->world;
    const IvaliceNativeCpuContext *c=w->cpu;
    const IvnReturnEpilogueProfile *v=p->profile;
    if((c->known&0xa000u)!=0xa000u || !c->depth || c->depth>c->frame_limit)return IVN_RETURN;
    uint32_t sp=c->r[13];
    const IvnFrame *f=c->frames+c->depth-1;
    if((sp&3u) || sp>UINT32_MAX-32u || f->cpu || f->mode!=31 || f->tag!=v->stop ||
       f->sp!=sp+32u || sp<c->banks[0].low || sp+32u>c->banks[0].high ||
       physical_overlap(sp,32,0x04000000u,0x01000000u))return IVN_RETURN;
    uint32_t physical;
    IvnRegion *r;
    size_t off;
    IvnResult z=window(w,0,sp,32,&physical,&r,&off);
    if(z!=IVN_OK)return z;
    unsigned mappings=0;
    for(size_t i=0;i<w->map_count;++i){const IvnMap *m=w->maps+i;
        if(!m->cpu && physical_overlap(m->guest,m->size,sp,32)){
            if(sp<m->guest || (uint64_t)sp+32>(uint64_t)m->guest+m->size ||
               (m->permissions&(IVN_R|IVN_W))!=(IVN_R|IVN_W))return IVN_MEMORY;
            ++mappings;
        }}
    if(mappings!=1)return IVN_MEMORY;
    for(unsigned i=0;i<32;++i)if(r->permissions[off+i]!=(IVN_R|IVN_W))return IVN_MEMORY;
    const uint32_t code_pc[5]={v->pc[0],v->pc[1],v->stop,v->call_pc,v->prologue_pc};
    for(unsigned i=0;i<5;++i){uint32_t loc;
        IvnRegion *cr;
        size_t co;
        z=window(w,0,code_pc[i],4,&loc,&cr,&co);
        if(z!=IVN_OK)return z;
        if(physical_overlap(physical,32,loc,4))return IVN_MEMORY;
    }
    for(size_t i=0;i<w->target_count;++i){const IvnTarget *t=w->targets+i;
        uint32_t loc;
        IvnRegion *tr;
        size_t to;
        z=window(w,t->cpu,t->pc,t->thumb?2u:4u,&loc,&tr,&to);
        if(z!=IVN_OK)return z;
        if(physical_overlap(physical,32,loc,t->thumb?2u:4u))return IVN_MEMORY;
    }
    const IvaliceNativeCpuContext *peer=w->cpu+1;
    if(!(peer->known&0x2000u) || peer->r[13]>peer->banks[0].high)return IVN_UNKNOWN_VALUE;
    uint32_t cursor=peer->r[13],high=peer->banks[0].high;
    while(cursor<high){const IvnMap *m=NULL;
        for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==1 && cursor>=w->maps[i].guest &&
            cursor<(uint64_t)w->maps[i].guest+w->maps[i].size){if(m)return IVN_MEMORY;
            m=w->maps+i;
        }
        if(!m)return IVN_MEMORY;
        uint64_t end=(uint64_t)m->guest+m->size;
        if(end>high)end=high;
        uint32_t loc=m->physical+cursor-m->guest;
        if(physical_overlap(physical,32,loc,(uint32_t)(end-cursor)))return IVN_MEMORY;
        cursor=(uint32_t)end;
    }
    StackInput result={{0},0,0,sp};
    unsigned index=0;
    for(unsigned reg=0;reg<16;++reg)if(v->restore_mask&(1u<<reg)){
        unsigned state=r->state[off+4*index];
        for(unsigned k=1;k<4;++k)if(r->state[off+4*index+k]!=state)return IVN_UNKNOWN_VALUE;
        if(state==IVN_KNOWN){for(unsigned k=0;k<4;++k)result.word[index]|=(uint32_t)r->bytes[off+4*index+k]<<(8*k);
            result.known|=1u<<index;
        }
        else if(state==IVN_OPAQUE && reg!=15)result.opaque|=1u<<reg;
        else return IVN_UNKNOWN_VALUE;
        ++index;
    }
    if(index!=8 || !(result.known&0x80u) || result.word[7]!=f->tag)return IVN_RETURN;
    *out=result;
    return IVN_OK;
}
static IvnResult preflight(const IvnReturnEpilogueInput *h,const IvnReturnEpiloguePackage *p,StackInput *stack)
{
    if(!h || h->package!=p || h->phase>2)return IVN_INVALID;
    IvnResult z=package_storage(p,&h->input);
    if(z!=IVN_OK)return z;
    z=package_storage(p,&h->reference);
    if(z!=IVN_OK)return z;
    z=package_storage(p,&h->predecessor.state);
    if(z!=IVN_OK)return z;
    z=ivn_return_epilogue_profile(p);
    if(z!=IVN_OK)return z;
    z=origin_matches(p);
    if(z!=IVN_OK)return z;
    if(h->input_bridge.world!=&h->input.world || h->reference_bridge.world!=&h->reference.world ||
       !bridge_equal(&h->input_bridge,&h->reference_bridge))return IVN_INVALID;
    z=equal(&h->input,&h->reference);
    if(z!=IVN_OK)return z;
    z=ivn_state_separate(&h->input.world,&h->input.journal,&h->reference.world,&h->reference.journal);
    if(z!=IVN_OK)return z;
    z=ivn_state_separate(&h->input.world,&h->input.journal,&h->predecessor.state.world,&h->predecessor.state.journal);
    if(z!=IVN_OK)return z;
    const IvnWorld *w=&h->input.world;
    const IvaliceNativeCpuContext *c=w->cpu,*peer=w->cpu+1;
    const IvnPortDelayPending *pending=&w->port_pending;
    const IvnArmBridge *b=&h->input_bridge;
    const IvnReturnEpilogueProfile *v=p->profile;
    if(!ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing() || !w->prepared || !w->external_quiescent ||
       c->blocked || c->halted || c->deadline || (c->cpsr&63u)!=31u ||
       (c->known&((1u<<v->result_register)|0xa000u))!=((1u<<v->result_register)|0xa000u) ||
       c->r[15]!=v->pc[0] || !peer->blocked || peer->halted || !pending->active || w->event_count ||
       w->ipc.master_enable[0] || w->ipc.master_enable[1] || w->next_cpu ||
       !w->quantum[0] || w->quantum[0]>16 || !w->quantum[1] || w->quantum[1]>16 ||
       w->remaining>w->quantum[0])return IVN_UNSUPPORTED;
    if((peer->known&0xe000u)!=0xe000u || peer->depth!=pending->depth || peer->r[15]!=w->port_delay.pc ||
       peer->continuation!=w->port_delay.pc+2 || peer->r[13]!=pending->sp || peer->r[14]!=pending->lr ||
       (peer->cpsr&255u)!=pending->control || memcmp(peer->frames,pending->frames,peer->depth*sizeof(IvnFrame)))return IVN_RETURN;
    if(c->steps>c->step_limit || c->step_limit-c->steps<2 || c->memory_ops>c->memory_limit || c->memory_limit-c->memory_ops<8 ||
       w->now>w->time_limit || w->time_limit-w->now<2 || w->turns>w->turn_limit || w->turn_limit-w->turns<2 ||
       peer->deadline<=w->now || peer->deadline-w->now<=2 || b->cycles[0]>=UINT64_MAX-10 ||
       b->compiled_instructions[0]>UINT64_MAX-2)return IVN_LIMIT;
    z=ivn_journal_reserve(&h->input.journal,w,1);
    if(z!=IVN_OK)return z;
    if(h->input.target_count!=p->origin_count)return IVN_INVALID;
    for(size_t i=0;i<p->origin_count;++i)if(!target_equal(h->input.targets+i,p->origin_targets+i))return IVN_INVALID;
    for(unsigned c0=0;c0<2;++c0)if(!bank_equal(b->bank+c0,p->producer->bank+c0))return IVN_INVALID;
    const uint32_t pc[5]={v->pc[0],v->pc[1],v->stop,v->call_pc,v->prologue_pc};
    const uint32_t word[5]={v->word[0],v->word[1],v->stop_word,v->call_word,v->prologue_word};
    uint32_t locations[5];
    for(unsigned i=0;i<5;++i){z=code(w,pc[i],word[i],i!=1,locations+i);
        if(z!=IVN_OK)return z;
        for(unsigned k=0;k<i;++k)if(physical_overlap(locations[i],4,locations[k],4))return IVN_MEMORY;
    }
    return stack_input(&h->input,p,stack);
}
static IvnResult transform(IvnStateCopy *a,const IvnReturnEpiloguePackage *p)
{
    const IvnReturnEpilogueProfile *v=p->profile;
    IvnTarget *targets=malloc((a->target_count+2)*sizeof(IvnTarget));
    if(!targets)return IVN_LIMIT;
    memcpy(targets,a->targets,a->target_count*sizeof(IvnTarget));
    size_t count=a->target_count;
    uint32_t pc[3]={v->pc[0],v->pc[1],v->stop},word[3]={v->word[0],v->word[1],v->stop_word};
    IvnRegion *r[3];
    size_t off[3];
    IvnResult z=IVN_OK;
    for(unsigned i=0;i<3;++i){uint32_t physical;
        z=code(&a->world,pc[i],word[i],0,&physical);
        if(z!=IVN_OK)break;
        z=window(&a->world,0,pc[i],4,&physical,r+i,off+i);
        if(z!=IVN_OK)break;
        if(!contains(targets,count,pc[i]))targets[count++]=(IvnTarget){0,pc[i],0,31};
    }
    if(z!=IVN_OK){free(targets);
        return z;
    }
    free(a->targets);
    a->targets=targets;
    a->target_count=a->world.target_count=count;
    a->world.targets=targets;
    for(unsigned i=0;i<3;++i)memset(r[i]->permissions+off[i],IVN_R|IVN_X,4);
    return IVN_OK;
}
static void endpoint(IvnStateCopy *e,const IvnStateCopy *h,const IvnReturnEpiloguePackage *p,const StackInput *s)
{
    const IvnReturnEpilogueProfile *v=p->profile;
    IvaliceNativeCpuContext *c=e->world.cpu;
    unsigned index=0;
    c->r[0]=h->world.cpu[0].r[v->result_register];
    c->known|=1u;
    for(unsigned r=0;r<16;++r)if(v->restore_mask&(1u<<r)){
        c->r[r]=s->word[index];
        if(s->known&(1u<<index))c->known|=1u<<r;
        else c->known&=~(1u<<r);
        ++index;
    }
    c->r[13]=s->sp+32;
    c->known|=0xa000u;
    --c->depth;
    c->steps+=2;
    c->memory_ops+=8;
    e->world.now+=2;
    e->world.turns+=2;
    unsigned q=e->world.quantum[0],r=e->world.remaining;
    e->world.remaining=r>=2?r-2:(q-(2-r)%q)%q;
    e->world.next_cpu=0;
    IvnEvent event={IVN_RETURNED,0,v->pc[1],v->stop,h->world.cpu[0].depth,h->world.now+1};
    e->events[e->journal.count++]=event;
    e->world.events[0]=event;
}
static void witness(const IvnStateCopy *a,const IvnArmBridge *b,const IvnReturnEpilogueInput *h,
                    const StackInput *stack,unsigned stage,IvnReturnEpilogueWitness *out)
{
    IvnReturnEpilogueWitness v={0};
    IvnPostClassificationWitness *s=&v.scalar;
    const IvnWorld *w=&a->world;
    const IvaliceNativeCpuContext *c=w->cpu;
    const IvnFrame *f=h->input.world.cpu[0].frames+h->input.world.cpu[0].depth-1;
    s->version=1;
    s->stage=stage;
    s->destination=h->package->profile->result_register;
    memcpy(s->r,c->r,sizeof(s->r));
    s->known=c->known;
    s->cpsr=c->cpsr;
    s->flags_known=c->flags_known;
    for(unsigned i=0;i<2;++i){s->steps[i]=w->cpu[i].steps;
        s->memory[i]=w->cpu[i].memory_ops;
        s->cycles[i]=b->cycles[i];
        s->compiled[i]=b->compiled_instructions[i];
        s->path[i]=b->path_hash[i];
        s->quantum[i]=w->quantum[i];
    }
    s->now=w->now;
    s->turns=w->turns;
    s->deadline=w->cpu[1].deadline;
    s->next_cpu=w->next_cpu;
    s->remaining=w->remaining;
    s->pending=w->port_pending.active;
    s->event_count=w->event_count;
    s->journal_count=a->journal.count;
    s->journal_capacity=a->journal.capacity;
    v.depth=c->depth;
    v.frame_cpu=f->cpu;
    v.frame_tag=f->tag;
    v.frame_mode=f->mode;
    v.frame_sp=f->sp;
    memcpy(v.saved_words,stack->word,sizeof(v.saved_words));
    v.known_words=stack->known;
    v.opaque_registers=stack->opaque;
    *out=v;
}
IvnResult ivn_return_epilogue_observe(const IvnReturnEpilogueInput *h,const IvnReturnEpiloguePackage *p,
                                     IvnReturnEpilogueWitness *out)
{
    if(!h || h->phase==1)return IVN_INVALID;
    StackInput stack;
    IvnResult z=preflight(h,p,&stack);
    if(z!=IVN_OK)return z;
    z=output_storage(out,sizeof(*out),h,p);
    if(z!=IVN_OK)return z;
    if(h->phase==2){z=endpoint_equal(&h->actual,&h->expected,&h->input);
        if(z!=IVN_OK || h->bridge.world!=&h->actual.world ||
           h->expected_bridge.world!=&h->expected.world || !bridge_equal(&h->bridge,&h->expected_bridge))return IVN_INVALID;
        witness(&h->actual,&h->bridge,h,&stack,1,out);
        z=endpoint_equal(&h->actual,&h->expected,&h->input);
        if(z!=IVN_OK)return z;
    }
    else witness(&h->input,&h->input_bridge,h,&stack,0,out);
    return equal(&h->input,&h->reference)==IVN_OK && bridge_equal(&h->input_bridge,&h->reference_bridge)?IVN_OK:IVN_INVALID;
}
void ivn_return_epilogue_input_release(IvnReturnEpilogueInput *h)
{
    if(h){ivn_post_classification_input_release(&h->predecessor);
        ivn_state_release(&h->input);
        ivn_state_release(&h->reference);
        ivn_state_release(&h->actual);
        ivn_state_release(&h->expected);
        memset(h,0,sizeof(*h));
        free(h);
    }
}
const IvnStateCopy *ivn_return_epilogue_actual(const IvnReturnEpilogueInput *h)
{return !h || h->phase==1?NULL:(h->phase==2?&h->actual:&h->input);
}
const IvnArmBridge *ivn_return_epilogue_bridge(const IvnReturnEpilogueInput *h)
{return !h || h->phase==1?NULL:(h->phase==2?&h->bridge:&h->input_bridge);
}
IvnResult ivn_return_epilogue_storage_separate(const IvnReturnEpilogueInput *h,
    const IvnReturnEpiloguePackage *p,const void *span,size_t size)
{
    if(!h || h->phase!=2 || h->package!=p || !span || !size ||
       size>UINTPTR_MAX-(uintptr_t)span)return IVN_INVALID;
    return output_storage(span,size,h,p);
}
IvnResult ivn_return_epilogue_produce_input(IvnStateCopy *a,IvnArmBridge *b,
    const IvnReturnEpiloguePackage *p,IvnReturnEpilogueInput **out)
{
    IvnResult z=package_storage(p,a);
    if(z!=IVN_OK)return z;
    if(!b || b->world!=&a->world || !out || *out || !ivn_checked_bus_inert() ||
       !ivn_return_epilogue_flat_timing())return IVN_INVALID;
    z=owner_storage(out,sizeof(*out),a);
    if(z!=IVN_OK)return z;
    z=owner_storage(b,sizeof(*b),a);
    if(z!=IVN_OK)return z;
    if(overlap(out,sizeof(*out),b,sizeof(*b)))return IVN_INVALID;
    MetadataSpan spans[32];
    unsigned count=0;
    z=metadata(p,spans,&count);
    if(z!=IVN_OK)return z;
    for(unsigned i=0;i<count;++i)if(overlap(out,sizeof(*out),spans[i].base,spans[i].size) ||
        overlap(b,sizeof(*b),spans[i].base,spans[i].size))return IVN_INVALID;
    z=ivn_return_epilogue_profile(p);
    if(z!=IVN_OK)return z;
    z=origin_matches(p);
    if(z!=IVN_OK)return z;
    IvnReturnEpilogueInput *h=calloc(1,sizeof(*h));
    if(!h)return IVN_LIMIT;
    h->package=p;
    z=ivn_post_classification_produce_input(a,b,p->producer,&h->predecessor);
    if(z==IVN_OK)z=ivn_post_classification_admit(a,b,p->producer,&h->predecessor);
    if(z==IVN_OK){IvnPostClassificationWitness observed;
        z=ivn_post_classification_run(a,b,p->producer,&h->predecessor,&observed);
        if(z==IVN_DONE){const IvnStateCopy *before=&h->predecessor.state;
            if(a->world.cpu[0].r[15]!=p->profile->pc[0] || a->world.cpu[0].steps-before->world.cpu[0].steps!=13 ||
               a->world.cpu[0].memory_ops-before->world.cpu[0].memory_ops!=1 || a->journal.count-before->journal.count!=2 ||
               a->world.now-before->world.now!=13 || b->cycles[0]-h->predecessor.bridge.cycles[0]!=13 ||
               b->compiled_instructions[0]-h->predecessor.bridge.compiled_instructions[0]!=13)z=IVN_UNSUPPORTED;
            else z=IVN_OK;
        }else if(z==IVN_OK)z=IVN_INVALID;
    }
    /* Both clones are of ACTUAL just verified234, never of its expected world. */
    if(z==IVN_OK)z=clone(&h->input,a);
    if(z==IVN_OK)z=clone(&h->reference,a);
    if(z==IVN_OK){h->input_bridge=*b;
        h->input_bridge.world=&h->input.world;
        h->reference_bridge=*b;
        h->reference_bridge.world=&h->reference.world;
        StackInput stack;
        z=preflight(h,p,&stack);
        if(z==IVN_OK)z=equal(a,&h->input);
        if(z==IVN_OK && !bridge_equal(b,&h->input_bridge))z=IVN_INVALID;
    }
    if(z!=IVN_OK){ivn_return_epilogue_input_release(h);
        return z;
    }
    *out=h;
    return IVN_OK;
}
typedef struct Run {IvnReturnEpilogueInput *h;
    const IvnReturnEpiloguePackage *p;
    unsigned cursor;
    uint32_t hash;
} Run;
static IvnResult step(IvnWorld *w,unsigned cpu,void *arg)
{
    Run *r=arg;
    IvnReturnEpilogueInput *h=r->h;
    unsigned i=r->cursor;
    if(cpu || i>=2 || w!=&h->actual.world || w->cpu[0].r[15]!=r->p->profile->pc[i] ||
       !ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing())return IVN_UNSUPPORTED;
    IvnResult z=ivn_return_epilogue_profile(r->p);
    if(z!=IVN_OK)return z;
    z=ivn_journal_reserve(&h->actual.journal,w,i?1u:0u);
    if(z!=IVN_OK)return z;
    uint64_t memory=w->cpu[0].memory_ops;
    z=ivn_arm_step(&h->bridge,0);
    if(z!=IVN_OK)return z;
    if(!ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing() ||
       w->cpu[0].memory_ops!=memory+(i?8u:0u) || w->event_count!=(i?1u:0u) ||
       !ivn_cpu_state_equal(w->cpu+1,h->input.world.cpu+1))return IVN_INVALID;
    r->hash=(r->hash^r->p->profile->pc[i])*16777619u;
    if(h->bridge.cycles[0]!=h->input_bridge.cycles[0]+(i?10u:1u) ||
       h->bridge.compiled_instructions[0]!=h->input_bridge.compiled_instructions[0]+i+1u ||
       h->bridge.path_hash[0]!=r->hash)return IVN_INVALID;
    z=ivn_journal_drain(&h->actual.journal,w);
    if(z==IVN_OK)++r->cursor;
    return z;
}
IvnResult ivn_return_epilogue_run(IvnReturnEpilogueInput *h,const IvnReturnEpiloguePackage *p,
                                 IvnReturnEpilogueWitness *out)
{
    if(!h || h->phase)return IVN_INVALID;
    StackInput stack;
    IvnResult z=preflight(h,p,&stack);
    if(z!=IVN_OK)return z;
    z=output_storage(out,sizeof(*out),h,p);
    if(z!=IVN_OK)return z;
    z=clone(&h->actual,&h->input);
    if(z==IVN_OK)z=transform(&h->actual,p);
    if(z==IVN_OK)z=clone(&h->expected,&h->actual);
    if(z==IVN_OK){endpoint(&h->expected,&h->input,p,&stack);
        h->bridge=h->input_bridge;
        h->bridge.world=&h->actual.world;
        for(unsigned c=0;c<2;++c)h->bridge.bank[c]=p->bank[c];
        h->expected_bridge=h->bridge;
        h->expected_bridge.world=&h->expected.world;
        h->expected_bridge.active=0;
        h->expected_bridge.hooks=1;
        h->expected_bridge.memory_index=8;
        h->expected_bridge.opaque_restored=stack.opaque;
        h->expected_bridge.call_hooks=0;
        h->expected_bridge.site=p->bank[0].sites+1;
        h->expected_bridge.cycles[0]+=10;
        h->expected_bridge.compiled_instructions[0]+=2;
        for(unsigned i=0;i<2;++i)h->expected_bridge.path_hash[0]=(h->expected_bridge.path_hash[0]^p->profile->pc[i])*16777619u;
        z=package_storage(p,&h->actual);
        if(z==IVN_OK)z=package_storage(p,&h->expected);
        if(z==IVN_OK)z=output_storage(out,sizeof(*out),h,p);
    }
    if(z!=IVN_OK){ivn_state_release(&h->actual);
        ivn_state_release(&h->expected);
        return z;
    }
    h->phase=1;
    Run run={h,p,0,h->input_bridge.path_hash[0]};
    const IvnNativeStep callbacks[2]={step,step};
    z=ivn_run_counted_to_stop(&h->actual.world,callbacks,&run,0,p->profile->stop);
    if(z!=IVN_DONE)return z==IVN_OK?IVN_INVALID:z;
    z=endpoint_equal(&h->actual,&h->expected,&h->input);
    if(z==IVN_OK && (run.cursor!=2 || !bridge_equal(&h->bridge,&h->expected_bridge) ||
       !ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing()))z=IVN_INVALID;
    if(z==IVN_OK)z=equal(&h->input,&h->reference);
    if(z!=IVN_OK)return z;
    h->phase=2;
    z=ivn_return_epilogue_observe(h,p,out);
    if(z!=IVN_OK){h->phase=1;
        return z;
    }return IVN_DONE;
}
static IvnResult output_storage(const void *out,size_t n,const IvnReturnEpilogueInput *h,
                                const IvnReturnEpiloguePackage *p)
{
    if(!h || overlap(out,n,h,sizeof(*h)))return IVN_INVALID;
    const IvnStateCopy *owners[5]={&h->predecessor.state,&h->input,&h->reference,&h->actual,&h->expected};
    for(unsigned i=0;i<5;++i)if(owners[i]->world.prepared){IvnResult z=owner_storage(out,n,owners[i]);
        if(z!=IVN_OK)return z;
    }
    MetadataSpan spans[32];
    unsigned count=0;
    IvnResult z=metadata(p,spans,&count);
    if(z!=IVN_OK)return z;
    for(unsigned i=0;i<count;++i)if(overlap(out,n,spans[i].base,spans[i].size))return IVN_INVALID;
    const IvnArmBank *groups[2]={h->predecessor.bridge.bank,h->input_bridge.bank};
    for(unsigned g=0;g<2;++g)for(unsigned c=0;c<2;++c){const IvnArmBank *b=groups[g]+c;
        if(b->site_count>65536 || b->edge_count>65536)return IVN_INVALID;
        if((b->site_count && overlap(out,n,b->sites,b->site_count*sizeof(IvnArmSite))) ||
           (b->edge_count && overlap(out,n,b->edges,b->edge_count*sizeof(IvnArmEdge))))return IVN_INVALID;
    }
    return IVN_OK;
}
IvnResult ivn_return_epilogue_profile(const IvnReturnEpiloguePackage *p)
{
    if(!p || !p->profile || !p->producer || ivn_post_classification_profile(p->producer)!=IVN_OK)return IVN_INVALID;
    const IvnReturnEpilogueProfile *v=p->profile;
    if(v->version!=1 || v->result_register!=p->producer->producer->profile->destination ||
       v->result_register<4 || v->result_register>11 || v->pc[0]!=p->producer->profile->stop[1] ||
       v->pc[0]>UINT32_MAX-7 || v->pc[1]!=v->pc[0]+4 ||
       (v->restore_mask&~0x9ffeu) || !(v->restore_mask&0x8000u) || bits(v->restore_mask)!=8 ||
       !(v->restore_mask&(1u<<v->result_register)) || v->word[0]!=(0xe1a00000u|v->result_register) ||
       v->word[1]!=(0xe8bd0000u|v->restore_mask) || v->prologue_word!=(0xe92d4000u|(v->restore_mask&0x7fffu)) ||
       v->stop<4 || v->call_pc!=v->stop-4)return IVN_INVALID;
    uint32_t pcs[5]={v->pc[0],v->pc[1],v->stop,v->call_pc,v->prologue_pc};
    for(unsigned i=0;i<5;++i){if((pcs[i]&3u) || pcs[i]>UINT32_MAX-3)return IVN_INVALID;
        for(unsigned k=0;k<i;++k)if(pcs[i]==pcs[k])return IVN_INVALID;
    }
    int64_t delta=(int64_t)v->prologue_pc-v->call_pc-8;
    if(delta%4 || delta< -33554432 || delta>33554428 ||
       v->call_word!=(0xeb000000u|((uint32_t)(delta/4)&0xffffffu)))return IVN_INVALID;
    if(!p->origin_targets || !p->origin_count || p->origin_count>65534 ||
       !contains(p->origin_targets,p->origin_count,v->stop) || !contains(p->origin_targets,p->origin_count,v->call_pc) ||
       !contains(p->origin_targets,p->origin_count,v->prologue_pc))return IVN_INVALID;
    if(p->bank[0].cpu || p->bank[0].site_count!=3 || p->bank[0].edge_count!=2 ||
       !p->bank[0].sites || !p->bank[0].edges || p->bank[1].cpu!=1 || p->bank[1].site_count || p->bank[1].edge_count)return IVN_INVALID;
    for(unsigned c=0;c<2;++c)if(!v->compiled_cpu[c] || v->compiled_cpu[c]()!=c || p->bank[c].compiled_cpu!=v->compiled_cpu[c])return IVN_INVALID;
    if(!v->function[0] || !v->function[1] || v->function[0]==v->function[1])return IVN_INVALID;
    const IvnArmSite expected[3]={
        {v->pc[0],v->word[0],1u<<v->result_register,1,0,IVNA_DATA,0,v->function[0],0},
        {v->pc[1],v->word[1],0x2000,(v->restore_mask&0x7fff)|0x2000,0,IVNA_RETURN,v->restore_mask,v->function[1],0},
        {v->stop,v->stop_word,0,0,0,IVNA_DATA,0,NULL,0}};
    for(unsigned i=0;i<3;++i){const IvnArmSite *a=p->bank[0].sites+i,*b=expected+i;
        if(a->pc!=b->pc || a->word!=b->word || a->reads!=b->reads || a->writes!=b->writes ||
           a->flags_required!=b->flags_required || a->kind!=b->kind || a->register_list!=b->register_list ||
           a->fn!=b->fn || a->thumb)return IVN_INVALID;
    }
    if(p->bank[0].edges[0].from!=v->pc[0] || p->bank[0].edges[0].to!=v->pc[1] ||
       p->bank[0].edges[1].from!=v->pc[1] || p->bank[0].edges[1].to!=v->stop)return IVN_INVALID;
    return IVN_OK;
}
