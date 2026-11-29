#include "ivalice_native_post_classification.h"
#include "ivalice_native_checked_bus.h"
#include "ivalice_native_schedule.h"
#include <stdlib.h>
#include <string.h>

/* This file implements ONE fixed source shape. No opcode evaluator, caller-
 * supplied endpoint, generic continuation framework or serialized-world API. */
static IvnResult guards(const IvnStateCopy *s)
{
    if(!s || s->count>1024 || s->map_count>8192 || s->target_count>65536 ||
       s->journal.capacity!=s->journal_capacity || s->journal_capacity>65536 ||
       s->journal_capacity>SIZE_MAX/sizeof(IvnEvent))return IVN_INVALID;
    return ivn_state_guards(s);
}
static IvnResult clone(IvnStateCopy *a,const IvnStateCopy *b)
{
    IvnResult z=guards(b);if(z!=IVN_OK)return z;
    z=ivn_state_copy(a,&b->world,&b->journal);
    if(z==IVN_OK)memcpy(a->events,b->events,b->journal_capacity*sizeof(IvnEvent));
    return z;
}
static IvnResult equal(const IvnStateCopy *a,const IvnStateCopy *b)
{
    IvnResult z=guards(a);if(z!=IVN_OK)return z;z=guards(b);if(z!=IVN_OK)return z;
    z=ivn_state_equal(&a->world,&a->journal,&b->world,&b->journal);
    if(z==IVN_OK && (a->journal_capacity!=b->journal_capacity ||
       memcmp(a->events,b->events,a->journal_capacity*sizeof(IvnEvent)) ||
       memcmp(a->world.events,b->world.events,sizeof(a->world.events))))return IVN_INVALID;
    return z;
}
static int span_overlap(const void *a,size_t n,const void *b,size_t m)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return !a || !b || !n || !m || n>UINTPTR_MAX-x || m>UINTPTR_MAX-y || (x<y+m && y<x+n);
}
/* The existing state-copy owner also retains bookkeeping arrays and 16-byte
 * canaries around each backing allocation. World-only separation omits these.
 * This bound matches the pinned project-owned state-copy implementation. */
static IvnResult owner_storage(const void *out,size_t n,const IvnStateCopy *s)
{
    IvnResult z=guards(s);if(z!=IVN_OK)return z;
    if(span_overlap(out,n,s,sizeof(*s)) || span_overlap(out,n,s->allocations,s->count*3*sizeof(uint8_t*)) ||
       span_overlap(out,n,s->sizes,s->count*sizeof(uint32_t)))return IVN_INVALID;
    for(size_t i=0;i<s->count;++i){if(s->sizes[i]>64u*1024u*1024u)return IVN_LIMIT;
        for(unsigned k=0;k<3;++k)if(span_overlap(out,n,s->allocations[i*3+k],(size_t)s->sizes[i]+32u))return IVN_INVALID;}
    return ivn_state_storage_separate(out,n,&s->world,&s->journal);
}
static int bank_equal(const IvnArmBank *a,const IvnArmBank *b)
{return a->cpu==b->cpu && a->compiled_cpu==b->compiled_cpu && a->sites==b->sites &&
    a->site_count==b->site_count && a->edges==b->edges && a->edge_count==b->edge_count;}
static int bridge_equal(const IvnArmBridge *a,const IvnArmBridge *b)
{
    if(!bank_equal(a->bank,b->bank) || !bank_equal(a->bank+1,b->bank+1))return 0;
#define SAME(f) if(a->f!=b->f)return 0
    SAME(reject);SAME(active);SAME(hooks);SAME(memory_index);SAME(opaque_restored);SAME(call_hooks);SAME(site);
    SAME(exchange_address);SAME(exchange_width);SAME(exchange_old);SAME(exchange_new);
    SAME(port_bank_sha256);SAME(port_site_sha256);SAME(port_pc_convention);
    for(unsigned i=0;i<2;++i){SAME(cycles[i]);SAME(compiled_instructions[i]);SAME(path_hash[i]);
        SAME(compiled_bank_sha256[i]);SAME(compiled_site_sha256[i]);}
#undef SAME
    return 1;
}
static IvnResult window(const IvnWorld *w,unsigned cpu,uint32_t addr,uint32_t size,
                        uint32_t *physical,IvnRegion **region,size_t *offset)
{
    const IvnMap *m=NULL;IvnRegion *r=NULL;
    if(!size || (uint64_t)addr+size>UINT64_C(0x100000000))return IVN_MEMORY;
    for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==cpu && addr>=w->maps[i].guest &&
        (uint64_t)addr+size<=(uint64_t)w->maps[i].guest+w->maps[i].size){if(m)return IVN_MEMORY;m=w->maps+i;}
    if(!m)return IVN_MEMORY;*physical=m->physical+(addr-m->guest);
    for(size_t i=0;i<w->region_count;++i)if(*physical>=w->regions[i].physical &&
        (uint64_t)*physical+size<=(uint64_t)w->regions[i].physical+w->regions[i].size){
        if(r)return IVN_MEMORY;r=w->regions+i;}
    if(!r)return IVN_MEMORY;*region=r;*offset=*physical-r->physical;return IVN_OK;
}
static int overlaps(uint32_t a,uint32_t n,uint32_t b,uint32_t m)
{return (uint64_t)a<(uint64_t)b+m && (uint64_t)b<(uint64_t)a+n;}
static uint32_t branch_word(uint32_t from,uint32_t to,unsigned cond,unsigned link)
{return cond<<28|0x0a000000u|link<<24|((uint32_t)(((int64_t)to-from-8)/4)&0xffffffu);}
static int branch_ok(uint32_t from,uint32_t to)
{int64_t d=(int64_t)to-from-8;return !(to&3u) && !(d%4) && d>=-33554432 && d<=33554428;}
static void site_fields(const IvnPostClassificationProfile *p,unsigned i,IvnArmSite *s)
{
    memset(s,0,sizeof(*s));s->pc=p->pc[i];s->word=p->word[i];s->fn=p->function[i];s->kind=IVNA_DATA;
    switch(i){
    case IVNP_TEST_CALLBACK:s->reads=1u<<p->test[0];break;
    case IVNP_TEST_MASK:s->reads=1u<<p->test[1];break;
    case IVNP_SKIP_CALLBACK:case IVNP_SELECT_MASK:s->flags_required=IVN_Z;s->kind=IVNA_BRANCH;break;
    case IVNP_JOIN:s->kind=IVNA_BRANCH;break;
    case IVNP_STORE:s->reads=(1u<<p->store_base)|(1u<<p->store_value);s->kind=IVNA_STORE;break;
    case IVNP_COPY_MASK:s->reads=1u<<p->restore;s->writes=1;break;
    case IVNP_CALL_BOTH:case IVNP_CALL_IRQ:s->reads=1u<<13;s->writes=1u<<14;s->kind=IVNA_CALL;break;
    default:
        switch((i-IVNP_BOTH_MRS)%6){
        case 0:s->writes=1u<<p->status;s->flags_required=IVN_FLAGS;s->kind=IVNA_MRS;break;
        case 1:s->reads=1u<<p->status;s->writes=1u<<p->temp;break;
        case 2:s->reads=(1u<<p->temp)|1u;s->writes=1u<<p->temp;break;
        case 3:s->reads=1u<<p->temp;s->kind=IVNA_MSR;break;
        case 4:s->reads=1u<<p->status;s->writes=1;break;
        case 5:s->reads=0x6000;s->kind=IVNA_RETURN;break;
        }
    }
}
static int site_equal(const IvnArmSite *a,const IvnArmSite *b)
{return a->pc==b->pc && a->word==b->word && a->reads==b->reads && a->writes==b->writes &&
    a->flags_required==b->flags_required && a->kind==b->kind && a->register_list==b->register_list &&
    a->fn==b->fn && a->thumb==b->thumb;}
static void edges(const IvnPostClassificationProfile *p,IvnArmEdge e[IVNP_EDGES])
{
    const unsigned a[11]={0,1,1,2,3,4,5,5,6,8,7};
    const unsigned b[11]={1,21,2,3,4,5,6,8,9,15,22};unsigned k=0;
    for(unsigned i=0;i<11;++i)e[k++]=(IvnArmEdge){p->pc[a[i]],b[i]<21?p->pc[b[i]]:p->stop[b[i]-21]};
    for(unsigned h=9;h<=15;h+=6){for(unsigned i=0;i<5;++i)e[k++]=(IvnArmEdge){p->pc[h+i],p->pc[h+i+1]};
        e[k++]=(IvnArmEdge){p->pc[h+5],h==9?p->pc[7]:p->stop[1]};}
}
IvnResult ivn_post_classification_profile(const IvnPostClassificationPackage *v)
{
    if(!v || !v->profile || !v->producer || !v->producer->profile)return IVN_INVALID;
    const IvnPostClassificationProfile *p=v->profile;const IvnResultClassificationProfile *old=v->producer->profile;
    if(ivn_result_classification_profile(old)!=IVN_OK || p->version!=1 || p->pc[0]!=old->stop[0] ||
       p->pc[3]!=old->stop[1] || p->pc[0]>UINT32_MAX-43 || p->pc[3]!=p->pc[0]+16)return IVN_INVALID;
    unsigned regs[6]={p->test[0],p->test[1],p->restore,p->store_base,p->store_value,old->destination};
    for(unsigned i=0;i<6;++i){if(regs[i]<4 || regs[i]>11)return IVN_INVALID;
        for(unsigned k=0;k<i;++k)if(regs[k]==regs[i])return IVN_INVALID;}
    if(p->status<1 || p->status>3 || p->temp<1 || p->temp>3 || p->status==p->temp)return IVN_INVALID;
    uint32_t A=p->pc[0],B=p->pc[3];uint32_t pcs[9]={A,A+4,A+12,B,B+4,B+8,B+12,B+16,B+20};
    if(p->stop[0]!=A+8 || p->stop[1]!=B+24 || p->stop_word[0]!=(0xe12fff30u|p->test[0]) ||
       p->stop_word[1]!=(0xe1a00000u|old->destination))return IVN_INVALID;
    for(unsigned i=0;i<9;++i)if(p->pc[i]!=pcs[i])return IVN_INVALID;
    if(!branch_ok(A+4,A+12) || !branch_ok(B+8,B+20) || !branch_ok(B+12,p->pc[9]) ||
       !branch_ok(B+16,B+24) || !branch_ok(B+20,p->pc[15]))return IVN_INVALID;
    uint32_t words[9]={0xe3500000u|(p->test[0]<<16),branch_word(A+4,A+12,0,0),
        0xe1c000b4u|(p->store_base<<16)|(p->store_value<<12),0xe3500000u|(p->test[1]<<16),
        0xe1a00000u|p->restore,branch_word(B+8,B+20,0,0),branch_word(B+12,p->pc[9],14,1),
        branch_word(B+16,B+24,14,0),branch_word(B+20,p->pc[15],14,1)};
    for(unsigned i=0;i<9;++i)if(p->word[i]!=words[i])return IVN_INVALID;
    for(unsigned h=9;h<=15;h+=6){uint32_t mask=h==9?0xc0u:0x80u;
        if(p->pc[h]>UINT32_MAX-23)return IVN_INVALID;
        uint32_t hw[6]={0xe10f0000u|(p->status<<12),0xe3c00000u|(p->status<<16)|(p->temp<<12)|mask,
            0xe1800000u|(p->temp<<16)|(p->temp<<12),0xe121f000u|p->temp,
            0xe2000000u|(p->status<<16)|mask,0xe12fff1e};
        for(unsigned k=0;k<6;++k)if(p->pc[h+k]!=p->pc[h]+4*k || p->word[h+k]!=hw[k])return IVN_INVALID;}
    if(v->bank[0].cpu || v->bank[0].site_count!=23 || v->bank[0].edge_count!=23 ||
       !v->bank[0].sites || !v->bank[0].edges || v->bank[1].cpu!=1 ||
       v->bank[1].site_count || v->bank[1].edge_count)return IVN_UNSUPPORTED;
    for(unsigned c=0;c<2;++c)if(!p->compiled_cpu[c] || p->compiled_cpu[c]()!=c ||
        v->bank[c].compiled_cpu!=p->compiled_cpu[c])return IVN_UNSUPPORTED;
    for(unsigned i=0;i<23;++i){uint32_t pc=i<21?p->pc[i]:p->stop[i-21];
        if(pc&3u || pc>UINT32_MAX-3)return IVN_INVALID;
        for(unsigned k=0;k<i;++k)if(pc==(k<21?p->pc[k]:p->stop[k-21]))return IVN_INVALID;
        IvnArmSite want={0};if(i<21){if(!p->function[i])return IVN_INVALID;site_fields(p,i,&want);
            for(unsigned k=0;k<i;++k)if(p->function[i]==p->function[k])return IVN_INVALID;}
        else{want.pc=pc;want.word=p->stop_word[i-21];want.kind=IVNA_DATA;}
        unsigned matches=0;for(unsigned k=0;k<23;++k)matches+=(unsigned)site_equal(&want,v->bank[0].sites+k);
        if(matches!=1)return IVN_UNSUPPORTED;}
    IvnArmEdge want[23];edges(p,want);
    for(unsigned i=0;i<23;++i){unsigned n=0;for(unsigned k=0;k<23;++k)
        n+=want[i].from==v->bank[0].edges[k].from && want[i].to==v->bank[0].edges[k].to;
        if(n!=1)return IVN_UNSUPPORTED;}
    return IVN_OK;
}
static IvnResult storage(const IvnStateCopy *a,const IvnArmBridge *b,const IvnPostClassificationPackage *p)
{
    IvnResult z=guards(a);if(z!=IVN_OK)return z;
    if(!b || b->world!=&a->world || !p || !p->profile || !p->producer || !p->producer->profile ||
       !p->origin_targets || !p->origin_count || p->origin_count>65513)return IVN_INVALID;
    const void *obj[]={b,p,p->profile,p->producer,p->producer->profile,p->origin_targets,p->bank[0].sites,p->bank[0].edges};
    size_t len[]={sizeof(*b),sizeof(*p),sizeof(*p->profile),sizeof(*p->producer),sizeof(*p->producer->profile),
        p->origin_count*sizeof(IvnTarget),23*sizeof(IvnArmSite),23*sizeof(IvnArmEdge)};
    for(unsigned i=0;i<8;++i){z=owner_storage(obj[i],len[i],a);if(z!=IVN_OK)return z;}
    return ivn_post_classification_profile(p);
}
static IvnResult input_separate(const IvnStateCopy *a,const IvnPostClassificationInput *h)
{
    if(!h)return IVN_INVALID;IvnResult z=guards(&h->state);if(z!=IVN_OK)return z;
    z=owner_storage(h,sizeof(*h),a);if(z!=IVN_OK)return z;
    if(h->bridge.world!=&h->state.world)return IVN_INVALID;
    return ivn_state_separate(&a->world,&a->journal,&h->state.world,&h->state.journal);
}
static void witness(const IvnStateCopy *a,const IvnArmBridge *b,const IvnPostClassificationPackage *p,
                    unsigned stage,IvnPostClassificationWitness *out)
{
    IvnPostClassificationWitness t={0};t.version=1;t.stage=stage;t.destination=p->producer->profile->destination;
    const IvnWorld *w=&a->world;memcpy(t.r,w->cpu[0].r,sizeof(t.r));
    t.known=w->cpu[0].known;t.cpsr=w->cpu[0].cpsr;t.flags_known=w->cpu[0].flags_known;
    for(unsigned c=0;c<2;++c){t.steps[c]=w->cpu[c].steps;t.memory[c]=w->cpu[c].memory_ops;
        t.cycles[c]=b->cycles[c];t.compiled[c]=b->compiled_instructions[c];t.path[c]=b->path_hash[c];t.quantum[c]=w->quantum[c];}
    t.now=w->now;t.turns=w->turns;t.deadline=w->cpu[1].deadline;t.next_cpu=w->next_cpu;t.remaining=w->remaining;
    t.pending=w->port_pending.active;t.event_count=w->event_count;t.journal_count=a->journal.count;t.journal_capacity=a->journal.capacity;
    *out=t;
}
static IvnResult output_storage(void *out,size_t n,const IvnStateCopy *a,const IvnArmBridge *b,
    const IvnPostClassificationPackage *p,const IvnPostClassificationInput *h)
{
    IvnResult z=owner_storage(out,n,a);if(z!=IVN_OK)return z;
    const void *objects[]={b,p,p->profile,p->producer,p->producer->profile,p->origin_targets,
        p->bank[0].sites,p->bank[0].edges,p->producer->origin_targets};
    if(p->producer->origin_count>65536)return IVN_INVALID;
    size_t lengths[]={sizeof(*b),sizeof(*p),sizeof(*p->profile),sizeof(*p->producer),sizeof(*p->producer->profile),
        p->origin_count*sizeof(IvnTarget),23*sizeof(IvnArmSite),23*sizeof(IvnArmEdge),p->producer->origin_count*sizeof(IvnTarget)};
    for(unsigned i=0;i<9;++i)if(lengths[i] && span_overlap(out,n,objects[i],lengths[i]))return IVN_INVALID;
    /* CURRENT post bank, retained classification package and retained current
     * input bridge are independent metadata lifetimes, not older-bank aliases. */
    const IvnArmBank *groups[3]={b->bank,p->producer->bank,h?h->bridge.bank:NULL};
    for(unsigned group=0;group<3;++group)if(groups[group])for(unsigned c=0;c<2;++c){
        const IvnArmBank *bank=groups[group]+c;
        if(bank->site_count>65536 || bank->edge_count>65536)return IVN_INVALID;
        if((bank->site_count && span_overlap(out,n,bank->sites,bank->site_count*sizeof(IvnArmSite))) ||
           (bank->edge_count && span_overlap(out,n,bank->edges,bank->edge_count*sizeof(IvnArmEdge))))return IVN_INVALID;}
    if(p->producer->producer_bank){
        if(span_overlap(out,n,p->producer->producer_bank,2*sizeof(IvnArmBank)))return IVN_INVALID;
        for(unsigned c=0;c<2;++c){const IvnArmBank *bank=p->producer->producer_bank+c;
            if(bank->site_count>65536 || bank->edge_count>65536)return IVN_INVALID;
            if((bank->site_count && span_overlap(out,n,bank->sites,bank->site_count*sizeof(IvnArmSite))) ||
               (bank->edge_count && span_overlap(out,n,bank->edges,bank->edge_count*sizeof(IvnArmEdge))))return IVN_INVALID;}
    }
    if(h){if(span_overlap(out,n,h,sizeof(*h)))return IVN_INVALID;
        z=owner_storage(out,n,&h->state);if(z!=IVN_OK)return z;}
    return IVN_OK;
}
IvnResult ivn_post_classification_observe(const IvnStateCopy *a,const IvnArmBridge *b,
    const IvnPostClassificationInput *h,const IvnPostClassificationPackage *p,IvnPostClassificationWitness *out)
{
    IvnResult z=storage(a,b,p);if(z!=IVN_OK)return z;z=input_separate(a,h);if(z!=IVN_OK)return z;
    z=equal(a,&h->state);if(z!=IVN_OK || !bridge_equal(b,&h->bridge))return IVN_INVALID;
    z=output_storage(out,sizeof(*out),a,b,p,h);if(z!=IVN_OK)return z;
    witness(a,b,p,0,out);return equal(a,&h->state)==IVN_OK && bridge_equal(b,&h->bridge)?IVN_OK:IVN_INVALID;
}
void ivn_post_classification_input_release(IvnPostClassificationInput *h)
{if(h){ivn_state_release(&h->state);memset(h,0,sizeof(*h));}}
IvnResult ivn_post_classification_produce_input(IvnStateCopy *a,IvnArmBridge *b,
    const IvnPostClassificationPackage *p,IvnPostClassificationInput *out)
{
    IvnResult z=storage(a,b,p);if(z!=IVN_OK)return z;
    if(!out)return IVN_INVALID;z=output_storage(out,sizeof(*out),a,b,p,NULL);if(z!=IVN_OK)return z;
    if(out->state.regions || out->state.events || out->state.maps || out->state.targets || out->state.allocations || out->state.sizes ||
       out->state.count || out->state.map_count || out->state.target_count || out->state.journal_capacity)return IVN_INVALID;
    IvnStateCopy before={0},expected={0};z=clone(&before,a);if(z==IVN_OK)z=clone(&expected,a);
    if(z==IVN_OK)z=ivn_result_classification_expected(&before,&expected,p->producer);
    IvnArmBridge want=*b;
    if(z==IVN_OK){want.active=0;want.hooks=1;want.memory_index=want.opaque_restored=want.call_hooks=0;
        want.site=NULL;for(size_t i=0;i<want.bank[0].site_count;++i)if(want.bank[0].sites[i].pc==p->producer->profile->entry+4)want.site=want.bank[0].sites+i;
        want.cycles[0]+=2;want.compiled_instructions[0]+=2;
        for(unsigned i=0;i<2;++i)want.path_hash[0]=(want.path_hash[0]^(p->producer->profile->entry+4*i))*16777619u;
        z=ivn_result_classification_run(a,b,p->producer);if(z==IVN_DONE)z=equal(a,&expected);else if(z==IVN_OK)z=IVN_INVALID;
        if(z==IVN_OK && !bridge_equal(b,&want))z=IVN_INVALID;}
    if(z==IVN_OK)z=clone(&out->state,a); /* ACTUAL, never expected. */
    if(z==IVN_OK){out->bridge=*b;out->bridge.world=&out->state.world;
        IvnPostClassificationWitness captured;z=ivn_post_classification_observe(a,b,out,p,&captured);
        if(z==IVN_OK)out->witness=captured;}
    if(z!=IVN_OK)ivn_post_classification_input_release(out);
    ivn_state_release(&expected);ivn_state_release(&before);return z;
}
/* Reject overlap with every live/saved stack suffix, including physical aliases. */
static IvnResult stacks(const IvnWorld *w,uint32_t physical,uint32_t size)
{
    for(unsigned c=0;c<2;++c)for(unsigned b=0;b<3;++b){const IvaliceNativeCpuContext *cpu=w->cpu+c;const IvnBank *bank=cpu->banks+b;
        unsigned mode=cpu->cpsr&31u,active=mode==31?0u:mode==18?1u:2u;uint32_t start;
        if(b==active){if(!(cpu->known&0x2000u))return IVN_UNKNOWN_VALUE;start=cpu->r[13];}
        else{if(!(bank->known&1)){if(!bank->known && !bank->spsr_known && !bank->low && bank->high==4)continue;return IVN_UNKNOWN_VALUE;}start=bank->sp;}
        while(start<bank->high){const IvnMap *map=NULL;for(size_t i=0;i<w->map_count;++i)
            if(w->maps[i].cpu==c && start>=w->maps[i].guest && (uint64_t)start<(uint64_t)w->maps[i].guest+w->maps[i].size)map=w->maps+i;
            if(!map)return IVN_MEMORY;uint64_t end=(uint64_t)map->guest+map->size;if(end>bank->high)end=bank->high;
            uint32_t loc;IvnRegion *r;size_t off;IvnResult z=window(w,c,start,(uint32_t)(end-start),&loc,&r,&off);
            if(z!=IVN_OK)return z;if(overlaps(physical,size,loc,(uint32_t)(end-start)))return IVN_MEMORY;start=(uint32_t)end;}
    }return IVN_OK;
}
typedef struct PostPath {unsigned role[14],n,store,early,call,ret,helper,mask;uint32_t stop;} PostPath;
static IvnResult select_path(const IvnWorld *w,const IvnPostClassificationProfile *p,PostPath *path)
{
    const IvaliceNativeCpuContext *c=w->cpu;memset(path,0,sizeof(*path));
    unsigned entry=c->r[15]==p->pc[0]?0:c->r[15]==p->pc[3]?1:2;
    if(entry==2 || !(c->known&(1u<<p->test[entry])))return IVN_UNKNOWN_VALUE;
    if(!entry){path->role[path->n++]=0;path->role[path->n++]=1;
        if(c->r[p->test[0]]){path->early=1;path->stop=p->stop[0];return IVN_OK;}
        path->store=1;path->role[path->n++]=2;}
    if((c->known&((1u<<p->test[1])|(1u<<p->restore)))!=((1u<<p->test[1])|(1u<<p->restore)))return IVN_UNKNOWN_VALUE;
    path->role[path->n++]=3;path->role[path->n++]=4;path->role[path->n++]=5;
    unsigned both=c->r[p->test[1]]!=0;path->mask=both?0xc0:0x80;path->helper=both?9:15;
    if(c->r[p->restore]&~path->mask)return IVN_UNSUPPORTED;
    path->call=path->n;path->role[path->n++]=both?6:8;
    for(unsigned i=0;i<6;++i)path->role[path->n++]=path->helper+i;
    path->ret=path->n-1;if(both)path->role[path->n++]=7;path->stop=p->stop[1];return IVN_OK;
}
static IvnResult data_span(const IvnWorld *w,const IvnPostClassificationPackage *v,
                           uint32_t *physical,IvnRegion **r,size_t *off)
{
    const IvnPostClassificationProfile *p=v->profile;const IvaliceNativeCpuContext *c=w->cpu;
    uint32_t need=2u|(1u<<p->store_base)|(1u<<p->store_value);
    if((c->known&need)!=need || c->r[1]!=c->r[p->store_base])return IVN_UNKNOWN_VALUE;
    uint32_t base=c->r[p->store_base];if((base&1u) || base>UINT32_MAX-5)return IVN_MEMORY;
    /* The checked bus routes DS I/O addresses before ordinary mapped RAM.
     * Supplying a writable backing alias cannot authorize that service route. */
    if(overlaps(base,6,0x04000000u,0x01000000u))return IVN_UNSUPPORTED;
    unsigned writable=0;
    for(size_t i=0;i<w->map_count;++i){const IvnMap *m=w->maps+i;
        if(!m->cpu && base>=m->guest && (uint64_t)base+6<=(uint64_t)m->guest+m->size &&
           (m->permissions&(IVN_R|IVN_W))==(IVN_R|IVN_W))++writable;}
    if(writable!=1)return IVN_MEMORY;
    IvnResult z=window(w,0,base,6,physical,r,off);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<6;++i)if((*r)->permissions[*off+i]!=(IVN_R|IVN_W) ||
        (*r)->state[*off+i]>IVN_SCRATCH || (i<4 && (*r)->state[*off+i]!=IVN_KNOWN))return IVN_MEMORY;
    *physical+=4;*off+=4;z=stacks(w,*physical,2);if(z!=IVN_OK)return z;
    for(size_t i=0;i<w->target_count;++i){const IvnTarget *t=w->targets+i;uint32_t loc;IvnRegion *cr;size_t co;
        z=window(w,t->cpu,t->pc,t->thumb?2:4,&loc,&cr,&co);if(z!=IVN_OK)return z;
        if(overlaps(*physical,2,loc,t->thumb?2:4))return IVN_MEMORY;}
    uint32_t peer;IvnRegion *pr;size_t po;z=window(w,1,w->port_delay.pc,4,&peer,&pr,&po);
    if(z!=IVN_OK)return z;return overlaps(*physical,2,peer,4)?IVN_MEMORY:IVN_OK;
}
static int target_equal(const IvnTarget *a,const IvnTarget *b)
{return a->cpu==b->cpu && a->pc==b->pc && a->thumb==b->thumb && a->mode==b->mode;}
static IvnResult transform(IvnStateCopy *a,const IvnPostClassificationPackage *p)
{
    if(a->target_count!=p->origin_count)return IVN_INVALID;
    for(size_t i=0;i<p->origin_count;++i){if(!target_equal(a->targets+i,p->origin_targets+i))return IVN_INVALID;
        for(size_t k=0;k<i;++k)if(target_equal(p->origin_targets+k,p->origin_targets+i))return IVN_INVALID;}
    IvnTarget *t=malloc((p->origin_count+23)*sizeof(*t));if(!t)return IVN_LIMIT;
    memcpy(t,a->targets,p->origin_count*sizeof(*t));size_t count=p->origin_count;IvnResult z=IVN_OK;
    uint32_t locations[23];IvnRegion *regions[23];size_t offsets[23];
    for(unsigned i=0;i<23 && z==IVN_OK;++i){uint32_t pc=i<21?p->profile->pc[i]:p->profile->stop[i-21];
        uint32_t word=i<21?p->profile->word[i]:p->profile->stop_word[i-21];
        z=ivn_check_instruction(&a->world,0,pc,4,word);if(z!=IVN_OK)break;
        z=window(&a->world,0,pc,4,locations+i,regions+i,offsets+i);if(z!=IVN_OK)break;
        for(unsigned k=0;k<i;++k)if(overlaps(locations[i],4,locations[k],4))z=IVN_MEMORY;
        if(z!=IVN_OK)break;z=stacks(&a->world,locations[i],4);if(z!=IVN_OK)break;
        uint32_t record;IvnRegion *rr;size_t ro;const IvaliceNativeCpuContext *c=a->world.cpu;
        if((c->known&2u) && window(&a->world,0,c->r[1],6,&record,&rr,&ro)==IVN_OK && overlaps(locations[i],4,record,6)){z=IVN_MEMORY;break;}
        uint32_t peer;IvnRegion *pr;size_t po;z=window(&a->world,1,a->world.port_delay.pc,4,&peer,&pr,&po);
        if(z!=IVN_OK)break;if(overlaps(locations[i],4,peer,4)){z=IVN_MEMORY;break;}
        IvnTarget next={0,pc,0,31};unsigned found=0;for(size_t k=0;k<count;++k)found+=(unsigned)target_equal(t+k,&next);
        if(!found)t[count++]=next;
    }
    if(z==IVN_OK){free(a->targets);a->targets=t;a->target_count=a->world.target_count=count;a->world.targets=t;
        for(unsigned i=0;i<23;++i)memset(regions[i]->permissions+offsets[i],IVN_R|IVN_X,4);}
    else free(t);return z;
}
static IvnResult preflight(const IvnStateCopy *a,const IvnArmBridge *b,const IvnPostClassificationPackage *p,PostPath *path)
{
    IvnResult z=storage(a,b,p);if(z!=IVN_OK)return z;const IvnWorld *w=&a->world;
    const IvaliceNativeCpuContext *c=w->cpu,*peer=w->cpu+1;const IvnPortDelayPending *d=&w->port_pending;
    if(!ivn_checked_bus_inert() || !w->prepared || !w->external_quiescent || c->blocked || c->halted || c->deadline ||
       (c->cpsr&0x3fu)!=0x1fu || !peer->blocked || peer->halted || !d->active ||
       w->event_count || w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
    if((c->known&0xe001u)!=0xe001u || (peer->known&0xe000u)!=0xe000u)return IVN_UNKNOWN_VALUE;
    unsigned dest=p->producer->profile->destination;unsigned entry=c->r[0]!=0;
    if(!(c->known&(1u<<dest)) || c->r[dest]!=c->r[0] || c->r[15]!=p->producer->profile->stop[entry])return IVN_INVALID;
    if(peer->depth!=d->depth || peer->r[15]!=w->port_delay.pc || peer->continuation!=w->port_delay.pc+2 ||
       peer->r[13]!=d->sp || peer->r[14]!=d->lr || (peer->cpsr&255u)!=d->control ||
       memcmp(peer->frames,d->frames,peer->depth*sizeof(IvnFrame)))return IVN_RETURN;
    z=select_path(w,p->profile,path);if(z!=IVN_OK)return z;unsigned n=path->n;
    if(c->steps>c->step_limit || c->step_limit-c->steps<n || w->now>w->time_limit || w->time_limit-w->now<n ||
       w->turns>w->turn_limit || w->turn_limit-w->turns<n || peer->deadline<=w->now || peer->deadline-w->now<=n ||
       b->cycles[0]>=UINT64_MAX-n || b->compiled_instructions[0]>UINT64_MAX-n || !w->quantum[0])return IVN_LIMIT;
    if(!path->early){if(c->depth>=c->frame_limit)return IVN_LIMIT;z=ivn_journal_reserve(&a->journal,w,2);if(z!=IVN_OK)return z;}
    if(path->store){if(c->memory_ops>=c->memory_limit)return IVN_LIMIT;uint32_t phys;IvnRegion *r;size_t off;
        z=data_span(w,p,&phys,&r,&off);if(z!=IVN_OK)return z;}
    for(unsigned c0=0;c0<2;++c0)if(!bank_equal(b->bank+c0,p->bank+c0))return IVN_UNSUPPORTED;
    for(unsigned i=0;i<23;++i){uint32_t pc=i<21?p->profile->pc[i]:p->profile->stop[i-21];uint32_t word=i<21?p->profile->word[i]:p->profile->stop_word[i-21];
        z=ivn_check_instruction(w,0,pc,4,word);if(z!=IVN_OK)return z;uint32_t phys;IvnRegion *r;size_t off;
        z=window(w,0,pc,4,&phys,&r,&off);if(z!=IVN_OK)return z;
        for(unsigned k=0;k<4;++k)if(r->permissions[off+k]!=(IVN_R|IVN_X))return IVN_MEMORY;}
    return IVN_OK;
}
IvnResult ivn_post_classification_admit(IvnStateCopy *a,IvnArmBridge *b,
    const IvnPostClassificationPackage *p,const IvnPostClassificationInput *h)
{
    IvnResult z=storage(a,b,p);if(z!=IVN_OK)return z;z=input_separate(a,h);if(z!=IVN_OK)return z;
    z=equal(a,&h->state);if(z!=IVN_OK || !bridge_equal(b,&h->bridge) || !ivn_checked_bus_inert())return IVN_INVALID;
    for(unsigned c=0;c<2;++c)if(!bank_equal(b->bank+c,p->producer->bank+c))return IVN_UNSUPPORTED;
    for(unsigned k=0;k<2;++k){unsigned matches=0;for(size_t i=0;i<b->bank[0].site_count;++i){const IvnArmSite *s=b->bank[0].sites+i;
        if(s->pc==p->producer->profile->stop[k] && s->word==p->profile->word[k?3:0] && !s->fn && !s->thumb &&
           !s->reads && !s->writes && !s->flags_required && !s->register_list && s->kind==IVNA_DATA)++matches;}
        if(matches!=1)return IVN_UNSUPPORTED;}
    IvnStateCopy dry={0};z=clone(&dry,a);if(z==IVN_OK)z=transform(&dry,p);
    IvnArmBridge db=*b;db.world=&dry.world;db.bank[0]=p->bank[0];db.bank[1]=p->bank[1];PostPath path;
    if(z==IVN_OK)z=preflight(&dry,&db,p,&path);
    if(z==IVN_OK){/* Failure-prone allocation/validation completed before commit. */
        free(a->targets);a->targets=dry.targets;dry.targets=NULL;a->target_count=a->world.target_count=dry.target_count;a->world.targets=a->targets;
        for(size_t i=0;i<a->count;++i)memcpy(a->regions[i].permissions,dry.regions[i].permissions,a->regions[i].size);
        b->bank[0]=p->bank[0];b->bank[1]=p->bank[1];}
    ivn_state_release(&dry);return z;
}
static uint32_t compare_zero(uint32_t x)
{return (x&IVN_N)|(x==0?IVN_Z:0)|IVN_C;}
static IvnResult endpoint(const IvnStateCopy *h,IvnStateCopy *e,const IvnPostClassificationPackage *p,const PostPath *path)
{
    const IvnPostClassificationProfile *v=p->profile;const IvnWorld *w=&h->world;IvnWorld *o=&e->world;
    IvaliceNativeCpuContext *c=o->cpu;uint32_t operand=w->cpu[0].r[path->early?v->test[0]:v->test[1]];
    c->cpsr=(c->cpsr&~IVN_FLAGS)|compare_zero(operand);c->flags_known=IVN_FLAGS;
    if(path->store){uint32_t phys;IvnRegion *r;size_t off;IvnResult z=data_span(o,p,&phys,&r,&off);if(z!=IVN_OK)return z;
        uint32_t value=w->cpu[0].r[v->store_value];r->bytes[off]=(uint8_t)value;r->bytes[off+1]=(uint8_t)(value>>8);
        r->state[off]=r->state[off+1]=IVN_KNOWN;++c->memory_ops;}
    if(!path->early){uint32_t status=c->cpsr,temp=(status&~path->mask)|w->cpu[0].r[v->restore];
        c->r[v->status]=status;c->r[v->temp]=temp;c->r[0]=status&path->mask;c->cpsr=(status&~255u)|(temp&255u);
        uint32_t call=v->pc[path->role[path->call]],ret=call+4,helper=v->pc[path->helper];
        c->r[14]=ret;c->known|=(1u<<v->status)|(1u<<v->temp)|0x4001u;
        c->frames[c->depth]=(IvnFrame){0,ret,31,c->r[13]};
        IvnEvent a={IVN_CALL,0,call,helper,ret,w->now+path->call};
        IvnEvent b={IVN_RETURNED,0,v->pc[path->role[path->ret]],ret,c->depth+1,w->now+path->ret};
        e->events[e->journal.count++]=a;e->events[e->journal.count++]=b;o->events[0]=b;}
    c->r[15]=path->stop;c->steps+=path->n;o->now+=path->n;o->turns+=path->n;
    unsigned q=w->quantum[0],r=w->next_cpu?0:w->remaining,n=path->n;
    o->next_cpu=0;o->remaining=r>n?r-n:(q-(n-r)%q)%q;return IVN_OK;
}
typedef struct PostRun {IvnStateCopy *a;IvnArmBridge *b;const IvnPostClassificationPackage *p;
    const IvnStateCopy *input;const PostPath *path;unsigned cursor;uint64_t cycles,compiled;uint32_t hash;} PostRun;
static IvnResult step(IvnWorld *w,unsigned cpu,void *opaque)
{
    PostRun *r=opaque;if(cpu || w!=&r->a->world || r->cursor>=r->path->n || !ivn_checked_bus_inert())return IVN_UNSUPPORTED;
    unsigned role=r->path->role[r->cursor];uint32_t pc=r->p->profile->pc[role];if(w->cpu[0].r[15]!=pc)return IVN_INVALID;
    uint64_t memory=w->cpu[0].memory_ops;IvnResult z=ivn_arm_step(r->b,0);if(z!=IVN_OK)return z;
    unsigned call=role==IVNP_CALL_BOTH || role==IVNP_CALL_IRQ,ret=role==IVNP_BOTH_RETURN || role==IVNP_IRQ_RETURN;
    if(!ivn_checked_bus_inert() || r->b->hooks!=1 || r->b->memory_index!=(unsigned)(role==IVNP_STORE) || r->b->opaque_restored ||
       r->b->call_hooks!=call || w->cpu[0].memory_ops!=memory+(unsigned)(role==IVNP_STORE) || w->event_count!=call+ret ||
       !ivn_cpu_state_equal(w->cpu+1,r->input->world.cpu+1))return IVN_INVALID;
    z=ivn_journal_drain(&r->a->journal,w);if(z!=IVN_OK)return z;
    r->hash=(r->hash^pc)*16777619u;++r->cursor;
    if(r->b->cycles[0]!=r->cycles+r->cursor || r->b->compiled_instructions[0]!=r->compiled+r->cursor ||
       r->b->path_hash[0]!=r->hash)return IVN_INVALID;
    return IVN_OK;
}
IvnResult ivn_post_classification_run(IvnStateCopy *a,IvnArmBridge *b,const IvnPostClassificationPackage *p,
    const IvnPostClassificationInput *h,IvnPostClassificationWitness *out)
{
    PostPath path;IvnResult z=preflight(a,b,p,&path);if(z!=IVN_OK)return z;z=input_separate(a,h);if(z!=IVN_OK)return z;
    z=output_storage(out,sizeof(*out),a,b,p,h);if(z!=IVN_OK)return z;
    /* Derive exact permitted host admission from still-live actual221 reference. */
    IvnStateCopy admitted={0},expected={0};z=clone(&admitted,&h->state);if(z==IVN_OK)z=transform(&admitted,p);
    IvnArmBridge allowed=h->bridge;allowed.bank[0]=p->bank[0];allowed.bank[1]=p->bank[1];
    if(z==IVN_OK)z=equal(a,&admitted);if(z==IVN_OK && !bridge_equal(b,&allowed))z=IVN_INVALID;
    IvnPostClassificationInput reference={0};
    if(z==IVN_OK)z=clone(&reference.state,a);
    if(z==IVN_OK){reference.bridge=*b;reference.bridge.world=&reference.state.world;
        IvnPostClassificationWitness probe;z=ivn_post_classification_observe(a,b,&reference,p,&probe);}
    /* Output separation was checked before dispatch; no premature exit record. */
    if(z==IVN_OK)z=clone(&expected,a);if(z==IVN_OK)z=endpoint(&reference.state,&expected,p,&path);
    PostRun run={a,b,p,&reference.state,&path,0,b->cycles[0],b->compiled_instructions[0],b->path_hash[0]};
    IvnArmBridge initial=*b;const IvnNativeStep callbacks[2]={step,step};
    if(z==IVN_OK)z=ivn_run_counted_to_stop(&a->world,callbacks,&run,0,path.stop);
    if(z==IVN_DONE){z=equal(a,&expected);if(z==IVN_OK && (run.cursor!=path.n || b->cycles[1]!=initial.cycles[1] ||
        b->compiled_instructions[1]!=initial.compiled_instructions[1] || b->path_hash[1]!=initial.path_hash[1] ||
        !ivn_checked_bus_inert()))z=IVN_INVALID;
        IvnArmBridge final_bridge=initial;final_bridge.active=0;final_bridge.hooks=1;
        final_bridge.memory_index=final_bridge.opaque_restored=final_bridge.call_hooks=0;
        final_bridge.site=NULL;uint32_t last=p->profile->pc[path.role[path.n-1]];
        for(size_t i=0;i<final_bridge.bank[0].site_count;++i)if(final_bridge.bank[0].sites[i].pc==last)final_bridge.site=final_bridge.bank[0].sites+i;
        final_bridge.cycles[0]+=path.n;final_bridge.compiled_instructions[0]+=path.n;final_bridge.path_hash[0]=run.hash;
        if(z==IVN_OK && !bridge_equal(b,&final_bridge))z=IVN_INVALID;
        if(z==IVN_OK){/* Keep full independent expected endpoint live through observation. */
            IvnPostClassificationInput final_ref={0};final_ref.state=expected;memset(&expected,0,sizeof(expected));
            final_ref.bridge=*b;final_ref.bridge.world=&final_ref.state.world;
            z=ivn_post_classification_observe(a,b,&final_ref,p,out);if(z==IVN_OK)out->stage=1;
            ivn_post_classification_input_release(&final_ref);if(z==IVN_OK)z=IVN_DONE;}}
    ivn_post_classification_input_release(&reference);ivn_state_release(&expected);ivn_state_release(&admitted);return z;
}
