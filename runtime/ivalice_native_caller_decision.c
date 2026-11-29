/* Project-owned fixed caller decision. Shared bridge/scheduler stay unchanged. */
#include "ivalice_native_caller_decision.h"
#include "ivalice_native_return_epilogue_abi.h"
#include "ivalice_native_checked_bus.h"
#include "ivalice_native_schedule.h"
#include <stdlib.h>
#include <string.h>

struct IvnCallerDecisionInput {
    const IvnCallerDecisionPackage *package;
    IvnReturnEpilogueInput *predecessor;
    IvnStateCopy input,reference,actual,expected;
    IvnArmBridge input_bridge,reference_bridge,bridge,expected_bridge;
    unsigned phase; /* 0 verified actual236,1 dispatched/terminal,2 completed */
};
typedef struct StackInput {uint32_t word[6],known,opaque,sp,taken;} StackInput;
static IvnResult output_storage(const void *,size_t,const IvnCallerDecisionInput *,
                                const IvnCallerDecisionPackage *);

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

typedef struct MetadataSpan {const void *base;size_t size;} MetadataSpan;
enum { METADATA_SPANS=40 };
static IvnResult metadata(const IvnCallerDecisionPackage *p,MetadataSpan *spans,unsigned *count)
{
    if(!p || !p->profile || !p->lineage || !p->producer || !p->producer->profile ||
       !p->producer->producer || !p->producer->producer->profile ||
       !p->producer->producer->producer || !p->producer->producer->producer->profile ||
       !p->producer->producer->producer->producer_bank)return IVN_INVALID;
    const IvnReturnEpiloguePackage *r=p->producer;
    const IvnPostClassificationPackage *q=r->producer;
    const IvnResultClassificationPackage *s=q->producer;
    if(!p->origin_targets || !p->origin_count || p->origin_count>4094 ||
       !r->origin_targets || !r->origin_count || r->origin_count>4096 ||
       !q->origin_targets || !q->origin_count || q->origin_count>4096 ||
       !s->origin_targets || !s->origin_count || s->origin_count>4096)return IVN_INVALID;
    unsigned n=0;
#define ADD(base,length) do {if((length)!=0){if(!(base) || n>=METADATA_SPANS)return IVN_INVALID;spans[n++]=(MetadataSpan){base,length};}}while(0)
    ADD(p,sizeof(*p));ADD(p->profile,sizeof(*p->profile));ADD(p->lineage,sizeof(*p->lineage));
    ADD(p->origin_targets,p->origin_count*sizeof(IvnTarget));
    ADD(r,sizeof(*r));ADD(r->profile,sizeof(*r->profile));ADD(r->origin_targets,r->origin_count*sizeof(IvnTarget));
    ADD(q,sizeof(*q));ADD(q->profile,sizeof(*q->profile));ADD(q->origin_targets,q->origin_count*sizeof(IvnTarget));
    ADD(s,sizeof(*s));ADD(s->profile,sizeof(*s->profile));ADD(s->origin_targets,s->origin_count*sizeof(IvnTarget));
    ADD(s->producer_bank,2*sizeof(IvnArmBank));
    const IvnArmBank *groups[5]={p->bank,r->bank,q->bank,s->bank,s->producer_bank};
    for(unsigned g=0;g<5;++g)for(unsigned c=0;c<2;++c){const IvnArmBank *b=groups[g]+c;
        if(b->site_count>65536 || b->edge_count>65536)return IVN_INVALID;
        ADD(b->sites,b->site_count*sizeof(IvnArmSite));ADD(b->edges,b->edge_count*sizeof(IvnArmEdge));
    }
#undef ADD
    *count=n;return IVN_OK;
}
static IvnResult package_storage(const IvnCallerDecisionPackage *p,const IvnStateCopy *s)
{
    /* Protect headers before dereferencing nested native configuration. */
    IvnResult z=owner_storage(p,sizeof(*p),s);if(z!=IVN_OK)return z;
    if(!p->profile || !p->lineage || !p->producer)return IVN_INVALID;
    z=owner_storage(p->profile,sizeof(*p->profile),s);if(z!=IVN_OK)return z;
    z=owner_storage(p->lineage,sizeof(*p->lineage),s);if(z!=IVN_OK)return z;
    const IvnReturnEpiloguePackage *r=p->producer;
    z=owner_storage(r,sizeof(*r),s);if(z!=IVN_OK)return z;
    if(!r->profile || !r->producer)return IVN_INVALID;
    z=owner_storage(r->profile,sizeof(*r->profile),s);if(z!=IVN_OK)return z;
    const IvnPostClassificationPackage *q=r->producer;
    z=owner_storage(q,sizeof(*q),s);if(z!=IVN_OK)return z;
    if(!q->profile || !q->producer)return IVN_INVALID;
    z=owner_storage(q->profile,sizeof(*q->profile),s);if(z!=IVN_OK)return z;
    const IvnResultClassificationPackage *t=q->producer;
    z=owner_storage(t,sizeof(*t),s);if(z!=IVN_OK)return z;
    if(!t->profile || !t->producer_bank)return IVN_INVALID;
    z=owner_storage(t->profile,sizeof(*t->profile),s);if(z!=IVN_OK)return z;
    z=owner_storage(t->producer_bank,2*sizeof(IvnArmBank),s);if(z!=IVN_OK)return z;
    MetadataSpan spans[METADATA_SPANS];unsigned count=0;
    z=metadata(p,spans,&count);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<count;++i){z=owner_storage(spans[i].base,spans[i].size,s);if(z!=IVN_OK)return z;}
    return IVN_OK;
}
static IvnResult copy_separate(const IvnStateCopy *copy,const IvnCallerDecisionInput *h,
                               const IvnCallerDecisionPackage *p)
{
    IvnResult z=guards(copy);if(z!=IVN_OK)return z;
#define SPAN(base,size) do {z=ivn_return_epilogue_storage_separate(h->predecessor,p->producer,base,size);if(z!=IVN_OK)return z;}while(0)
    SPAN(copy,sizeof(*copy));SPAN(copy->regions,copy->count*sizeof(*copy->regions));
    SPAN(copy->maps,copy->map_count*sizeof(*copy->maps));
    SPAN(copy->targets,copy->target_count*sizeof(*copy->targets));
    SPAN(copy->events,copy->journal_capacity*sizeof(*copy->events));
    SPAN(copy->allocations,copy->count*3*sizeof(*copy->allocations));SPAN(copy->sizes,copy->count*sizeof(*copy->sizes));
    for(size_t i=0;i<copy->count;++i)for(unsigned k=0;k<3;++k)SPAN(copy->allocations[3*i+k],(size_t)copy->sizes[i]+32u);
#undef SPAN
    return package_storage(p,copy);
}
static IvnResult parent_intact(const IvnCallerDecisionInput *h,const IvnCallerDecisionPackage *p)
{
    if(!h || !h->predecessor || h->package!=p)return IVN_INVALID;
    IvnReturnEpilogueWitness observed;
    IvnResult z=ivn_return_epilogue_observe(h->predecessor,p->producer,&observed);
    if(z!=IVN_OK)return z;
    const IvnStateCopy *actual=ivn_return_epilogue_actual(h->predecessor);
    const IvnArmBridge *bridge=ivn_return_epilogue_bridge(h->predecessor);
    /* The separate query rejects phase0 even though getters can expose it. The
     * factory also owns the successful run transition; neither check alone is
     * constructor authority for an arbitrary native caller. */
    z=ivn_return_epilogue_storage_separate(h->predecessor,p->producer,h,sizeof(*h));
    if(z!=IVN_OK || !actual || !bridge || bridge->world!=&actual->world)return IVN_INVALID;
    z=equal(actual,&h->input);
    if(z!=IVN_OK || h->input_bridge.world!=&h->input.world || !bridge_equal(bridge,&h->input_bridge))return IVN_INVALID;
    return IVN_OK;
}
static IvnResult output_storage(const void *out,size_t n,const IvnCallerDecisionInput *h,
                                const IvnCallerDecisionPackage *p)
{
    if(!h || overlap(out,n,h,sizeof(*h)))return IVN_INVALID;
    IvnResult z=ivn_return_epilogue_storage_separate(h->predecessor,p->producer,out,n);
    if(z!=IVN_OK)return z;
    const IvnStateCopy *owners[4]={&h->input,&h->reference,&h->actual,&h->expected};
    for(unsigned i=0;i<4;++i)if(owners[i]->world.prepared){z=owner_storage(out,n,owners[i]);if(z!=IVN_OK)return z;}
    MetadataSpan spans[METADATA_SPANS];unsigned count=0;z=metadata(p,spans,&count);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<count;++i)if(overlap(out,n,spans[i].base,spans[i].size))return IVN_INVALID;
    return IVN_OK;
}
static IvnResult origin_matches(const IvnCallerDecisionPackage *p)
{
    const IvnReturnEpiloguePackage *r=p->producer;
    size_t count=r->origin_count;
    if(count>p->origin_count || p->origin_count-count>3)return IVN_INVALID;
    for(size_t i=0;i<count;++i)if(!target_equal(p->origin_targets+i,r->origin_targets+i))return IVN_INVALID;
    uint32_t pc[3]={r->profile->pc[0],r->profile->pc[1],r->profile->stop};
    for(unsigned i=0;i<3;++i)if(!contains(p->origin_targets,count,pc[i])){
        IvnTarget next={0,pc[i],0,31};
        if(count>=p->origin_count || !target_equal(p->origin_targets+count,&next))return IVN_INVALID;
        ++count;
    }
    if(count!=p->origin_count)return IVN_INVALID;
    for(size_t i=0;i<count;++i)for(size_t j=0;j<i;++j)if(target_equal(p->origin_targets+i,p->origin_targets+j))return IVN_INVALID;
    return IVN_OK;
}
static uint32_t branch_word(uint32_t from,uint32_t to)
{
    int64_t delta=(int64_t)to-from-8;
    return UINT32_C(0xeb000000)|((uint32_t)(delta/4)&UINT32_C(0xffffff));
}
IvnResult ivn_caller_decision_profile(const IvnCallerDecisionPackage *p)
{
    if(!p || !p->profile || !p->producer || !p->lineage ||
       ivn_return_epilogue_profile(p->producer)!=IVN_OK || status_route_profile_validate(p->lineage)!=IVN_OK)return IVN_INVALID;
    const IvnCallerDecisionProfile *v=p->profile;
    const IvnReturnEpilogueProfile *r=p->producer->profile;
    const StatusRouteProfile *s=p->lineage;
    uint32_t mask=(s->outer_save&~0x4000u)|0x8000u;
    if(s->variant!=SRD_RETURN25 || v->version!=1 || v->pc[0]!=r->stop || r->stop_word!=0xe3500000u ||
       v->pc[0]>UINT32_MAX-11u || v->pc[1]!=v->pc[0]+4u || v->stop[0]!=v->pc[0]+8u ||
       v->stop[1]!=s->stop[0] || v->stop_word[1]!=s->stop_word[0] || v->restore_mask!=mask ||
       (mask&~0x8ff0u) || bits(mask)!=6 || v->word[0]!=0xe3500000u || v->word[1]!=(0xd8bd0000u|mask) ||
       s->stop[1]!=r->stop || s->pc[12]!=r->call_pc || s->pc[13]!=r->prologue_pc ||
       s->nested_save!=((r->restore_mask&0x7fffu)|0x4000u) ||
       r->call_word!=branch_word(s->pc[12],s->pc[13]) || r->prologue_word!=(0xe92d0000u|s->nested_save))return IVN_INVALID;
    uint32_t pc[4]={v->pc[0],v->pc[1],v->stop[0],v->stop[1]};
    for(unsigned i=0;i<4;++i){if((pc[i]&3u) || pc[i]>UINT32_MAX-3u)return IVN_INVALID;
        for(unsigned j=0;j<i;++j)if(pc[i]==pc[j])return IVN_INVALID;
    }
    if(!p->origin_targets || !p->origin_count || p->origin_count>4094 ||
       !contains(p->origin_targets,p->origin_count,v->pc[0]) ||
       !contains(p->origin_targets,p->origin_count,v->stop[1]) ||
       !contains(p->origin_targets,p->origin_count,s->pc[3]) || !contains(p->origin_targets,p->origin_count,s->pc[7]))return IVN_INVALID;
    if(p->bank[0].cpu || p->bank[0].site_count!=4 || p->bank[0].edge_count!=3 ||
       !p->bank[0].sites || !p->bank[0].edges || p->bank[1].cpu!=1 || p->bank[1].site_count || p->bank[1].edge_count ||
       !v->function[0] || !v->function[1] || v->function[0]==v->function[1])return IVN_INVALID;
    for(unsigned c=0;c<2;++c)if(!v->compiled_cpu[c] || v->compiled_cpu[c]()!=c ||
       p->bank[c].compiled_cpu!=v->compiled_cpu[c] || s->compiled_cpu[c]()!=c)return IVN_INVALID;
    const IvnArmSite sites[4]={
        {v->pc[0],v->word[0],1,0,0,IVNA_DATA,0,v->function[0],0},
        {v->pc[1],v->word[1],0x2000,(mask&0x7fff)|0x2000,IVN_N|IVN_Z|IVN_V,IVNA_RETURN,mask,v->function[1],0},
        {v->stop[0],v->stop_word[0],0,0,0,IVNA_DATA,0,NULL,0},
        {v->stop[1],v->stop_word[1],0,0,0,IVNA_DATA,0,NULL,0}};
    for(unsigned i=0;i<4;++i){const IvnArmSite *a=p->bank[0].sites+i,*b=sites+i;
        if(a->pc!=b->pc || a->word!=b->word || a->reads!=b->reads || a->writes!=b->writes ||
           a->flags_required!=b->flags_required || a->kind!=b->kind || a->register_list!=b->register_list || a->fn!=b->fn || a->thumb)return IVN_INVALID;
    }
    const IvnArmEdge edges[3]={{v->pc[0],v->pc[1]},{v->pc[1],v->stop[0]},{v->pc[1],v->stop[1]}};
    for(unsigned i=0;i<3;++i)if(p->bank[0].edges[i].from!=edges[i].from || p->bank[0].edges[i].to!=edges[i].to)return IVN_INVALID;
    return IVN_OK;
}
static IvnResult code(const IvnWorld *w,uint32_t pc,uint32_t word,unsigned exact_rx,uint32_t *physical)
{
    IvnResult z=ivn_check_instruction(w,0,pc,4,word);if(z!=IVN_OK)return z;
    IvnRegion *r;size_t off;z=window(w,0,pc,4,physical,&r,&off);if(z!=IVN_OK)return z;
    if(exact_rx)for(unsigned i=0;i<4;++i)if(r->permissions[off+i]!=(IVN_R|IVN_X))return IVN_MEMORY;
    return IVN_OK;
}
static IvnResult source_binding(const IvnStateCopy *a,const IvnCallerDecisionPackage *p,uint32_t locations[10],uint32_t *literal)
{
    const IvnCallerDecisionProfile *v=p->profile;const StatusRouteProfile *s=p->lineage;
    uint32_t pc[10]={v->pc[0],v->pc[1],v->stop[0],v->stop[1],s->pc[3],s->pc[4],s->pc[5],s->pc[6],s->pc[7],s->pc[12]};
    int64_t delta=(int64_t)s->literal_pc[1]-s->pc[4]-8;
    if(delta< -4095 || delta>4095)return IVN_INVALID;
    uint32_t load=0xe51fc000u|(delta>=0?0x800000u:0u)|(uint32_t)(delta>=0?delta:-delta);
    uint32_t word[10]={v->word[0],v->word[1],v->stop_word[0],v->stop_word[1],
        branch_word(s->pc[3],s->pc[4]),load,0xe3a03000u,0xe12fff1cu,0xe92d0000u|s->outer_save,
        branch_word(s->pc[12],s->pc[13])};
    for(unsigned i=0;i<10;++i){IvnResult z=code(&a->world,pc[i],word[i],i!=1 && i!=2,locations+i);
        if(z!=IVN_OK)return z;
        for(unsigned j=0;j<i;++j)if(physical_overlap(locations[i],4,locations[j],4))return IVN_MEMORY;
    }
    IvnRegion *r;size_t off;IvnResult z=window(&a->world,0,s->literal_pc[1],4,literal,&r,&off);
    if(z!=IVN_OK)return z;
    uint32_t value=0;
    for(unsigned i=0;i<4;++i){unsigned perms=r->permissions[off+i];
        if(r->state[off+i]!=IVN_KNOWN || (perms!=IVN_R && perms!=(IVN_R|IVN_W)))return IVN_MEMORY;
        value|=(uint32_t)r->bytes[off+i]<<(8*i);
    }
    if(value!=s->literal_value[1] || value!=s->pc[7])return IVN_INVALID;
    for(unsigned i=0;i<10;++i)if(physical_overlap(*literal,4,locations[i],4))return IVN_MEMORY;
    return IVN_OK;
}
static IvnResult stack_input(const IvnStateCopy *a,const IvnCallerDecisionPackage *p,StackInput *out)
{
    const IvnWorld *w=&a->world;const IvaliceNativeCpuContext *c=w->cpu;
    const IvnCallerDecisionProfile *v=p->profile;
    StackInput result={{0},0,0,c->r[13],0};
    result.taken=(c->r[0]==0 || (c->r[0]&IVN_N)!=0);
    /* Conditional failure must not inspect or require a single stack byte or
     * parent frame. R0/SP/PC/control are separately proven by preflight. */
    if(!result.taken){*out=result;return IVN_OK;}
    uint32_t sp=c->r[13];
    if(!c->depth || c->depth>c->frame_limit || c->depth>IVN_MAX_FRAMES ||
       (sp&3u) || sp>UINT32_MAX-24u || sp<c->banks[0].low || sp+24u>c->banks[0].high ||
       physical_overlap(sp,24,0x04000000u,0x01000000u))return IVN_RETURN;
    const IvnFrame *f=c->frames+c->depth-1;
    if(f->cpu || f->mode!=31 || f->tag!=v->stop[1] || f->sp!=sp+24u)return IVN_RETURN;
    uint32_t physical;IvnRegion *r;size_t off;
    IvnResult z=window(w,0,sp,24,&physical,&r,&off);if(z!=IVN_OK)return z;
    unsigned maps=0;
    for(size_t i=0;i<w->map_count;++i){const IvnMap *m=w->maps+i;
        if(!m->cpu && physical_overlap(m->guest,m->size,sp,24)){
            if(sp<m->guest || (uint64_t)sp+24>(uint64_t)m->guest+m->size ||
               (m->permissions&(IVN_R|IVN_W))!=(IVN_R|IVN_W))return IVN_MEMORY;
            ++maps;
        }
    }
    if(maps!=1)return IVN_MEMORY;
    for(unsigned i=0;i<24;++i)if(r->permissions[off+i]!=(IVN_R|IVN_W))return IVN_MEMORY;
    uint32_t locations[10],literal;z=source_binding(a,p,locations,&literal);if(z!=IVN_OK)return z;
    if(physical_overlap(physical,24,literal,4))return IVN_MEMORY;
    for(unsigned i=0;i<10;++i)if(physical_overlap(physical,24,locations[i],4))return IVN_MEMORY;
    for(size_t i=0;i<w->target_count;++i){const IvnTarget *t=w->targets+i;uint32_t loc;IvnRegion *cr;size_t co;
        z=window(w,t->cpu,t->pc,t->thumb?2u:4u,&loc,&cr,&co);if(z!=IVN_OK)return z;
        if(physical_overlap(physical,24,loc,t->thumb?2u:4u))return IVN_MEMORY;
    }
    const IvaliceNativeCpuContext *peer=w->cpu+1;
    if(!(peer->known&0x2000u) || peer->r[13]>peer->banks[0].high)return IVN_UNKNOWN_VALUE;
    uint32_t cursor=peer->r[13],high=peer->banks[0].high;
    while(cursor<high){const IvnMap *m=NULL;
        for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==1 && cursor>=w->maps[i].guest &&
           cursor<(uint64_t)w->maps[i].guest+w->maps[i].size){if(m)return IVN_MEMORY;m=w->maps+i;}
        if(!m)return IVN_MEMORY;
        uint64_t end=(uint64_t)m->guest+m->size;if(end>high)end=high;
        uint32_t loc=m->physical+cursor-m->guest;
        if(physical_overlap(physical,24,loc,(uint32_t)(end-cursor)))return IVN_MEMORY;
        cursor=(uint32_t)end;
    }
    unsigned index=0;
    for(unsigned reg=0;reg<16;++reg)if(v->restore_mask&(1u<<reg)){
        unsigned state=r->state[off+4*index];
        for(unsigned k=1;k<4;++k)if(r->state[off+4*index+k]!=state)return IVN_UNKNOWN_VALUE;
        if(state==IVN_KNOWN){for(unsigned k=0;k<4;++k)result.word[index]|=(uint32_t)r->bytes[off+4*index+k]<<(8*k);result.known|=1u<<index;}
        else if(state==IVN_OPAQUE && reg!=15)result.opaque|=1u<<reg;
        else return IVN_UNKNOWN_VALUE;
        ++index;
    }
    if(index!=6 || !(result.known&32u) || result.word[5]!=f->tag)return IVN_RETURN;
    *out=result;return IVN_OK;
}
static IvnResult preflight(const IvnCallerDecisionInput *h,const IvnCallerDecisionPackage *p,StackInput *stack)
{
    if(!h || h->package!=p || h->phase>2 || !h->predecessor)return IVN_INVALID;
    IvnResult z=package_storage(p,&h->input);if(z!=IVN_OK)return z;
    z=package_storage(p,&h->reference);if(z!=IVN_OK)return z;
    z=parent_intact(h,p);if(z!=IVN_OK)return z;
    z=ivn_caller_decision_profile(p);if(z!=IVN_OK)return z;
    z=origin_matches(p);if(z!=IVN_OK)return z;
    z=equal(&h->input,&h->reference);if(z!=IVN_OK)return z;
    if(h->input_bridge.world!=&h->input.world || h->reference_bridge.world!=&h->reference.world ||
       !bridge_equal(&h->input_bridge,&h->reference_bridge))return IVN_INVALID;
    z=ivn_state_separate(&h->input.world,&h->input.journal,&h->reference.world,&h->reference.journal);if(z!=IVN_OK)return z;
    z=copy_separate(&h->input,h,p);if(z!=IVN_OK)return z;
    z=copy_separate(&h->reference,h,p);if(z!=IVN_OK)return z;
    const IvnWorld *w=&h->input.world;const IvaliceNativeCpuContext *c=w->cpu,*peer=w->cpu+1;
    const IvnPortDelayPending *pending=&w->port_pending;const IvnArmBridge *b=&h->input_bridge;
    if(!ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing() || !w->prepared || !w->external_quiescent ||
       c->blocked || c->halted || c->deadline || (c->cpsr&63u)!=31u ||
       (c->known&0xa001u)!=0xa001u || c->r[15]!=p->profile->pc[0] ||
       !peer->blocked || peer->halted || !pending->active || w->event_count ||
       w->ipc.master_enable[0] || w->ipc.master_enable[1] || w->next_cpu ||
       !w->quantum[0] || w->quantum[0]>16 || !w->quantum[1] || w->quantum[1]>16 || w->remaining>w->quantum[0] ||
       h->input.journal.capacity!=512 || w->event_limit!=IVN_MAX_EVENTS)return IVN_UNSUPPORTED;
    if((peer->known&0xe000u)!=0xe000u || peer->depth!=pending->depth || peer->r[15]!=w->port_delay.pc ||
       peer->continuation!=w->port_delay.pc+2 || peer->r[13]!=pending->sp || peer->r[14]!=pending->lr ||
       (peer->cpsr&255u)!=pending->control || memcmp(peer->frames,pending->frames,peer->depth*sizeof(IvnFrame)))return IVN_RETURN;
    uint32_t locations[10],literal;z=source_binding(&h->input,p,locations,&literal);if(z!=IVN_OK)return z;
    z=stack_input(&h->input,p,stack);if(z!=IVN_OK)return z;
    unsigned data=stack->taken?6u:0u,events=stack->taken?1u:0u,cycles=stack->taken?8u:2u;
    if(c->steps>c->step_limit || c->step_limit-c->steps<2 || c->memory_ops>c->memory_limit || c->memory_limit-c->memory_ops<data ||
       w->now>w->time_limit || w->time_limit-w->now<2 || w->turns>w->turn_limit || w->turn_limit-w->turns<2 ||
       peer->deadline<=w->now || peer->deadline-w->now<=2 || b->cycles[0]>=UINT64_MAX-cycles ||
       b->compiled_instructions[0]>UINT64_MAX-2)return IVN_LIMIT;
    z=ivn_journal_reserve(&h->input.journal,w,events);if(z!=IVN_OK)return z;
    if(h->input.target_count!=p->origin_count)return IVN_INVALID;
    for(size_t i=0;i<p->origin_count;++i)if(!target_equal(h->input.targets+i,p->origin_targets+i))return IVN_INVALID;
    for(unsigned cpu=0;cpu<2;++cpu)if(!bank_equal(b->bank+cpu,p->producer->bank+cpu))return IVN_INVALID;
    return IVN_OK;
}
static IvnResult transform(IvnStateCopy *a,const IvnCallerDecisionPackage *p)
{
    const IvnCallerDecisionProfile *v=p->profile;
    if(a->target_count>4094)return IVN_LIMIT;
    IvnTarget *targets=malloc((a->target_count+2)*sizeof(*targets));if(!targets)return IVN_LIMIT;
    memcpy(targets,a->targets,a->target_count*sizeof(*targets));size_t count=a->target_count;
    uint32_t pc[4]={v->pc[0],v->pc[1],v->stop[0],v->stop[1]},word[4]={v->word[0],v->word[1],v->stop_word[0],v->stop_word[1]};
    IvnRegion *regions[4];size_t offsets[4];IvnResult z=IVN_OK;
    for(unsigned i=0;i<4;++i){uint32_t loc;
        z=code(&a->world,pc[i],word[i],0,&loc);if(z!=IVN_OK)break;
        z=window(&a->world,0,pc[i],4,&loc,regions+i,offsets+i);if(z!=IVN_OK)break;
        if(!contains(targets,count,pc[i])){
            if(count==a->target_count+2){z=IVN_INVALID;break;}
            targets[count++]=(IvnTarget){0,pc[i],0,31};
        }
    }
    if(z!=IVN_OK){free(targets);return z;}
    free(a->targets);a->targets=targets;a->target_count=a->world.target_count=count;a->world.targets=targets;
    for(unsigned i=0;i<4;++i)memset(regions[i]->permissions+offsets[i],IVN_R|IVN_X,4);
    return IVN_OK;
}
static void endpoint(IvnStateCopy *e,const IvnStateCopy *input,const IvnCallerDecisionPackage *p,const StackInput *stack)
{
    const IvnCallerDecisionProfile *v=p->profile;IvaliceNativeCpuContext *c=e->world.cpu;
    uint32_t value=input->world.cpu[0].r[0];
    c->cpsr=(c->cpsr&~IVN_FLAGS)|(value&IVN_N)|(value==0?IVN_Z:0u)|IVN_C;
    c->flags_known=IVN_FLAGS;
    if(stack->taken){unsigned index=0;
        for(unsigned reg=0;reg<16;++reg)if(v->restore_mask&(1u<<reg)){
            c->r[reg]=stack->word[index];
            if(stack->known&(1u<<index))c->known|=1u<<reg;else c->known&=~(1u<<reg);
            ++index;
        }
        c->r[13]=stack->sp+24u;c->known|=0xa000u;--c->depth;c->memory_ops+=6;
        IvnEvent event={IVN_RETURNED,0,v->pc[1],v->stop[1],input->world.cpu[0].depth,input->world.now+1};
        e->events[e->journal.count++]=event;e->world.events[0]=event;
    }
    c->r[15]=v->stop[stack->taken];c->known|=0x8000u;c->steps+=2;
    e->world.now+=2;e->world.turns+=2;
    unsigned q=e->world.quantum[0],r=e->world.remaining;
    e->world.remaining=r>=2?r-2:(q-(2-r)%q)%q;e->world.next_cpu=0;
}
static int event_equal(const IvnEvent *a,const IvnEvent *b)
{return a->kind==b->kind && a->cpu==b->cpu && a->pc==b->pc && a->a==b->a && a->b==b->b && a->time==b->time;}
static IvnResult endpoint_equal(const IvnStateCopy *a,const IvnStateCopy *b,const IvnStateCopy *input,unsigned taken)
{
    IvnResult z=guards(a);if(z!=IVN_OK)return z;z=guards(b);if(z!=IVN_OK)return z;z=guards(input);if(z!=IVN_OK)return z;
    size_t n=input->journal.count,cap=input->journal_capacity;
    if(taken>1 || n>cap || taken>cap-n || a->journal.count!=n+taken || b->journal.count!=n+taken ||
       a->journal_capacity!=cap || b->journal_capacity!=cap || a->world.event_count || b->world.event_count)return IVN_INVALID;
    z=ivn_state_equal(&a->world,&a->journal,&b->world,&b->journal);
    if(z!=IVN_OK || memcmp(a->world.cpu,b->world.cpu,sizeof(a->world.cpu)))return IVN_INVALID;
    if(taken && (!event_equal(a->events+n,b->events+n) || !event_equal(a->world.events,b->world.events)))return IVN_INVALID;
    const IvnStateCopy *outputs[2]={a,b};
    for(unsigned i=0;i<2;++i){const IvnStateCopy *s=outputs[i];
        if(memcmp(s->events,input->events,n*sizeof(IvnEvent)) ||
           memcmp(s->events+n+taken,input->events+n+taken,(cap-n-taken)*sizeof(IvnEvent)) ||
           memcmp(s->world.events+taken,input->world.events+taken,(IVN_MAX_EVENTS-taken)*sizeof(IvnEvent)))return IVN_INVALID;
    }
    return IVN_OK;
}
static void witness(const IvnStateCopy *a,const IvnArmBridge *b,const IvnCallerDecisionInput *h,const StackInput *stack,unsigned stage,IvnCallerDecisionWitness *out)
{
    IvnCallerDecisionWitness v={0};IvnPostClassificationWitness *s=&v.scalar;
    const IvnWorld *w=&a->world;const IvaliceNativeCpuContext *c=w->cpu;
    s->version=1;s->stage=stage;s->destination=0;memcpy(s->r,c->r,sizeof(s->r));
    s->known=c->known;s->cpsr=c->cpsr;s->flags_known=c->flags_known;
    for(unsigned i=0;i<2;++i){s->steps[i]=w->cpu[i].steps;s->memory[i]=w->cpu[i].memory_ops;
        s->cycles[i]=b->cycles[i];s->compiled[i]=b->compiled_instructions[i];s->path[i]=b->path_hash[i];s->quantum[i]=w->quantum[i];}
    s->now=w->now;s->turns=w->turns;s->deadline=w->cpu[1].deadline;s->next_cpu=w->next_cpu;s->remaining=w->remaining;
    s->pending=w->port_pending.active;s->event_count=w->event_count;s->journal_count=a->journal.count;s->journal_capacity=a->journal.capacity;
    v.taken=stack->taken;v.depth=c->depth;
    if(stack->taken){const IvaliceNativeCpuContext *before=h->input.world.cpu;
        const IvnFrame *f=before->frames+before->depth-1;
        v.frame_cpu=f->cpu;v.frame_tag=f->tag;v.frame_mode=f->mode;v.frame_sp=f->sp;
        memcpy(v.saved_words,stack->word,sizeof(v.saved_words));v.known_words=stack->known;v.opaque_registers=stack->opaque;
    }
    *out=v;
}
IvnResult ivn_caller_decision_observe(const IvnCallerDecisionInput *h,const IvnCallerDecisionPackage *p,IvnCallerDecisionWitness *out)
{
    if(!h || h->phase==1)return IVN_INVALID;
    StackInput stack;IvnResult z=preflight(h,p,&stack);if(z!=IVN_OK)return z;
    z=output_storage(out,sizeof(*out),h,p);if(z!=IVN_OK)return z;
    if(h->phase==2){z=endpoint_equal(&h->actual,&h->expected,&h->input,stack.taken);
        if(z!=IVN_OK || h->bridge.world!=&h->actual.world || h->expected_bridge.world!=&h->expected.world ||
           !bridge_equal(&h->bridge,&h->expected_bridge))return IVN_INVALID;
        witness(&h->actual,&h->bridge,h,&stack,1,out);
        z=endpoint_equal(&h->actual,&h->expected,&h->input,stack.taken);if(z!=IVN_OK)return z;
    }else witness(&h->input,&h->input_bridge,h,&stack,0,out);
    z=equal(&h->input,&h->reference);if(z!=IVN_OK)return z;
    return parent_intact(h,p);
}
void ivn_caller_decision_input_release(IvnCallerDecisionInput *h)
{
    if(h){ivn_return_epilogue_input_release(h->predecessor);ivn_state_release(&h->input);ivn_state_release(&h->reference);
        ivn_state_release(&h->actual);ivn_state_release(&h->expected);memset(h,0,sizeof(*h));free(h);}
}
const IvnStateCopy *ivn_caller_decision_actual(const IvnCallerDecisionInput *h)
{return !h || h->phase!=2?NULL:&h->actual;}
const IvnArmBridge *ivn_caller_decision_bridge(const IvnCallerDecisionInput *h)
{return !h || h->phase!=2?NULL:&h->bridge;}
IvnResult ivn_caller_decision_produce_input(IvnStateCopy *a,IvnArmBridge *b,const IvnCallerDecisionPackage *p,IvnCallerDecisionInput **out)
{
    IvnResult z=package_storage(p,a);if(z!=IVN_OK)return z;
    if(!b || b->world!=&a->world || !out || *out || !ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing())return IVN_INVALID;
    z=owner_storage(b,sizeof(*b),a);if(z!=IVN_OK)return z;
    z=owner_storage(out,sizeof(*out),a);if(z!=IVN_OK)return z;
    if(overlap(b,sizeof(*b),out,sizeof(*out)))return IVN_INVALID;
    MetadataSpan spans[METADATA_SPANS];unsigned count=0;z=metadata(p,spans,&count);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<count;++i)if(overlap(b,sizeof(*b),spans[i].base,spans[i].size) ||
       overlap(out,sizeof(*out),spans[i].base,spans[i].size))return IVN_INVALID;
    z=ivn_caller_decision_profile(p);if(z!=IVN_OK)return z;z=origin_matches(p);if(z!=IVN_OK)return z;
    IvnCallerDecisionInput *h=calloc(1,sizeof(*h));if(!h)return IVN_LIMIT;h->package=p;
    z=ivn_return_epilogue_produce_input(a,b,p->producer,&h->predecessor);
    if(z==IVN_OK){IvnReturnEpilogueWitness observed;
        z=ivn_return_epilogue_run(h->predecessor,p->producer,&observed);
        if(z==IVN_DONE)z=ivn_return_epilogue_observe(h->predecessor,p->producer,&observed);
        else if(z==IVN_OK)z=IVN_INVALID;
    }
    const IvnStateCopy *actual=NULL;const IvnArmBridge *bridge=NULL;
    if(z==IVN_OK){z=ivn_return_epilogue_storage_separate(h->predecessor,p->producer,h,sizeof(*h));
        if(z==IVN_OK){actual=ivn_return_epilogue_actual(h->predecessor);bridge=ivn_return_epilogue_bridge(h->predecessor);
            if(!actual || !bridge || bridge->world!=&actual->world || actual->world.cpu[0].r[15]!=p->profile->pc[0])z=IVN_INVALID;}}
    if(z==IVN_OK)z=clone(&h->input,actual);
    if(z==IVN_OK)z=clone(&h->reference,actual);
    if(z==IVN_OK){h->input_bridge=*bridge;h->input_bridge.world=&h->input.world;
        h->reference_bridge=*bridge;h->reference_bridge.world=&h->reference.world;
        StackInput stack;z=preflight(h,p,&stack);}
    if(z==IVN_OK)z=output_storage(out,sizeof(*out),h,p);
    if(z!=IVN_OK){ivn_caller_decision_input_release(h);return z;}
    *out=h;return IVN_OK;
}
typedef struct Run {IvnCallerDecisionInput *h;const IvnCallerDecisionPackage *p;unsigned cursor,taken;uint32_t hash;} Run;
static IvnResult step(IvnWorld *w,unsigned cpu,void *arg)
{
    Run *r=arg;IvnCallerDecisionInput *h=r->h;unsigned i=r->cursor;
    if(cpu || i>=2 || w!=&h->actual.world || w->cpu[0].r[15]!=r->p->profile->pc[i] ||
       !ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing())return IVN_UNSUPPORTED;
    IvnResult z=ivn_caller_decision_profile(r->p);if(z!=IVN_OK)return z;
    z=ivn_journal_reserve(&h->actual.journal,w,i && r->taken?1u:0u);if(z!=IVN_OK)return z;
    uint64_t memory=w->cpu[0].memory_ops;z=ivn_arm_step(&h->bridge,0);if(z!=IVN_OK)return z;
    if(!ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing() ||
       w->cpu[0].memory_ops!=memory+(i && r->taken?6u:0u) || w->event_count!=(i && r->taken?1u:0u) ||
       !ivn_cpu_state_equal(w->cpu+1,h->input.world.cpu+1))return IVN_INVALID;
    r->hash=(r->hash^r->p->profile->pc[i])*16777619u;
    unsigned cycles=i?(r->taken?8u:2u):1u;
    if(h->bridge.cycles[0]!=h->input_bridge.cycles[0]+cycles ||
       h->bridge.compiled_instructions[0]!=h->input_bridge.compiled_instructions[0]+i+1u ||
       h->bridge.path_hash[0]!=r->hash)return IVN_INVALID;
    if(!i){IvaliceNativeCpuContext expected;
        memcpy(&expected,h->input.world.cpu,sizeof(expected));
        uint32_t value=expected.r[0];
        expected.cpsr=(expected.cpsr&~IVN_FLAGS)|(value&IVN_N)|(value==0?IVN_Z:0u)|IVN_C;
        expected.flags_known=IVN_FLAGS;expected.r[15]=r->p->profile->pc[1];++expected.steps;
        if(memcmp(w->cpu,&expected,sizeof(expected)))return IVN_INVALID;
    }
    z=ivn_journal_drain(&h->actual.journal,w);
    if(z==IVN_OK && h->actual.journal.count!=h->input.journal.count+(i && r->taken?1u:0u))z=IVN_INVALID;
    if(z==IVN_OK)++r->cursor;
    return z;
}
IvnResult ivn_caller_decision_run(IvnCallerDecisionInput *h,const IvnCallerDecisionPackage *p,IvnCallerDecisionWitness *out)
{
    if(!h || h->phase)return IVN_INVALID;
    StackInput stack;IvnResult z=preflight(h,p,&stack);if(z!=IVN_OK)return z;
    z=output_storage(out,sizeof(*out),h,p);if(z!=IVN_OK)return z;
    z=clone(&h->actual,&h->input);if(z==IVN_OK)z=transform(&h->actual,p);
    if(z==IVN_OK)z=clone(&h->expected,&h->actual);
    if(z==IVN_OK){endpoint(&h->expected,&h->input,p,&stack);
        h->bridge=h->input_bridge;h->bridge.world=&h->actual.world;
        for(unsigned c=0;c<2;++c)h->bridge.bank[c]=p->bank[c];
        h->expected_bridge=h->bridge;h->expected_bridge.world=&h->expected.world;
        h->expected_bridge.active=0;h->expected_bridge.hooks=1;h->expected_bridge.memory_index=stack.taken?6u:0u;
        h->expected_bridge.opaque_restored=stack.opaque;h->expected_bridge.call_hooks=0;h->expected_bridge.site=p->bank[0].sites+1;
        h->expected_bridge.cycles[0]+=stack.taken?8u:2u;h->expected_bridge.compiled_instructions[0]+=2;
        for(unsigned i=0;i<2;++i)h->expected_bridge.path_hash[0]=(h->expected_bridge.path_hash[0]^p->profile->pc[i])*16777619u;
        z=copy_separate(&h->actual,h,p);if(z==IVN_OK)z=copy_separate(&h->expected,h,p);
        if(z==IVN_OK)z=output_storage(out,sizeof(*out),h,p);
    }
    if(z!=IVN_OK){ivn_state_release(&h->actual);ivn_state_release(&h->expected);return z;}
    Run run={h,p,0,stack.taken,h->input_bridge.path_hash[0]};
    z=output_storage(&run,sizeof(run),h,p);if(z!=IVN_OK)return z;
    const IvnNativeStep callbacks[2]={step,step};
    h->phase=1;
    z=ivn_run_counted_to_stop(&h->actual.world,callbacks,&run,0,p->profile->stop[stack.taken]);
    if(z!=IVN_DONE)return z==IVN_OK?IVN_INVALID:z;
    z=endpoint_equal(&h->actual,&h->expected,&h->input,stack.taken);
    if(z==IVN_OK && (run.cursor!=2 || !bridge_equal(&h->bridge,&h->expected_bridge) ||
       !ivn_checked_bus_inert() || !ivn_return_epilogue_flat_timing()))z=IVN_INVALID;
    if(z==IVN_OK)z=equal(&h->input,&h->reference);
    if(z==IVN_OK)z=parent_intact(h,p);
    if(z!=IVN_OK)return z;
    h->phase=2;z=ivn_caller_decision_observe(h,p,out);
    if(z!=IVN_OK){h->phase=1;return z;}return IVN_DONE;
}
