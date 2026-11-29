/* Fixed-shape parameterization of the reviewed project-owned authored guard.
 * Reference: public tests/status_route_contract.c. No decoder/evaluator/dispatch. */
#include "status_route_descriptor.h"
#include <string.h>

static unsigned bits(uint32_t x) { unsigned n=0;for(;x;x&=x-1)++n;return n; }
static int intersects(uint32_t a,uint32_t n,uint32_t b,uint32_t m) {
    return (uint64_t)a<(uint64_t)b+m && (uint64_t)b<(uint64_t)a+n;
}
static int host_overlap(const void* a,size_t n,const void* b,size_t m) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n>UINTPTR_MAX-x || m>UINTPTR_MAX-y || (n && m && x<y+m && y<x+n);
}
static int branch(uint32_t pc,uint32_t destination,unsigned link,uint32_t* word) {
    int64_t delta=(int64_t)destination-((int64_t)pc+8);
    if(delta%4 || delta<INT64_C(-33554432) || delta>INT64_C(33554428))return 0;
    *word=(link?UINT32_C(0xeb000000):UINT32_C(0xea000000))|((uint32_t)(delta/4)&0xffffffu);
    return 1;
}
static int literal(uint32_t pc,uint32_t address,unsigned destination,uint32_t* word) {
    int64_t delta=(int64_t)address-((int64_t)pc+8);
    if(delta < -4095 || delta > 4095)return 0;
    *word=(delta>=0?UINT32_C(0xe59f0000):UINT32_C(0xe51f0000))|
        (destination<<12)|(uint32_t)(delta>=0?delta:-delta);return 1;
}
IvnResult status_route_profile_validate(const StatusRouteProfile* p) {
    if(!p || p->version!=SRD_VERSION || !p->compiled_cpu[0] || !p->compiled_cpu[1])return IVN_INVALID;
    if(p->variant!=SRD_PREFIX23 && p->variant!=SRD_RETURN25)return IVN_UNSUPPORTED;
    unsigned count=p->variant,stops=count==23?4u:3u;
    if(p->caller_imm8>255 || p->caller_rotate4>15)return IVN_UNSUPPORTED;
    unsigned rotation=p->caller_rotate4*2u;
    uint32_t immediate=rotation?(p->caller_imm8>>rotation)|(p->caller_imm8<<(32u-rotation)):p->caller_imm8;
    if(p->caller_value!=immediate)return IVN_UNSUPPORTED;
    if((p->outer_save&~0x4ff0u) || (p->outer_save&0x4000u)!=0x4000u || bits(p->outer_save)!=6 ||
       (p->nested_save&~0x4ff8u) || (p->nested_save&0x4008u)!=0x4008u || bits(p->nested_save)!=8 ||
       (p->nested_save&p->outer_save)!=p->outer_save)return IVN_UNSUPPORTED;
    for(unsigned group=0;group<2;++group) {
        const uint32_t* destination=group?p->nested_destination:p->body_destination;
        const uint32_t* source=group?p->nested_source:p->body_source;
        uint32_t used=0,sources=0,save=group?p->nested_save:p->outer_save;
        for(unsigned i=0;i<4;++i) {
            unsigned r=destination[i];if(r<4 || r>11 || !(save&(1u<<r)) || (used&(1u<<r)))return IVN_UNSUPPORTED;
            if(source[i]>3 || (sources&(1u<<source[i])))return IVN_UNSUPPORTED;
            sources|=1u<<source[i];
            used|=1u<<r;
        }
    }
    const unsigned starts[6]={0,4,7,13,19,20};
    for(unsigned i=0;i<count;++i) {
        if((p->pc[i]&3u) || p->pc[i]>UINT32_MAX-8u || !p->function[i])return IVN_UNSUPPORTED;
        unsigned start=0;for(unsigned j=0;j<6;++j)if(starts[j]==i)start=1;
        if(i && !start && p->pc[i]!=p->pc[i-1]+4u)return IVN_UNSUPPORTED;
        for(unsigned j=0;j<i;++j)if(p->pc[i]==p->pc[j])return IVN_UNSUPPORTED;
    }
    for(unsigned i=count;i<25;++i)if(p->pc[i] || p->function[i])return IVN_UNSUPPORTED;
    const unsigned returns[4]={3,12,19,22};
    for(unsigned i=0;i<stops;++i) {
        if(p->stop[i]!=p->pc[returns[i]]+4u)return IVN_UNSUPPORTED;
        for(unsigned j=0;j<count;++j)if(p->stop[i]==p->pc[j])return IVN_UNSUPPORTED;
        for(unsigned j=0;j<i;++j)if(p->stop[i]==p->stop[j])return IVN_UNSUPPORTED;
    }
    if(count==25 && (p->stop[3]!=p->stop[2] || p->stop_word[3]!=p->stop_word[2]))return IVN_UNSUPPORTED;
    for(unsigned i=0;i<2;++i) {
        if((p->literal_pc[i]&3u) || p->literal_pc[i]>UINT32_MAX-4u)return IVN_UNSUPPORTED;
        for(unsigned j=0;j<count;++j)if(p->literal_pc[i]==p->pc[j])return IVN_UNSUPPORTED;
        for(unsigned j=0;j<stops;++j)if(p->literal_pc[i]==p->stop[j])return IVN_UNSUPPORTED;
    }
    if(p->literal_pc[0]==p->literal_pc[1] || p->literal_value[1]!=p->pc[7] ||
       (p->peer_pc&1u) || p->peer_pc>UINT32_MAX-4u)return IVN_UNSUPPORTED;
    uint32_t word;
    if(!literal(p->pc[0],p->literal_pc[0],1,&word) || !literal(p->pc[4],p->literal_pc[1],12,&word) ||
       !branch(p->pc[3],p->pc[4],1,&word) || !branch(p->pc[12],p->pc[13],1,&word) ||
       !branch(p->pc[18],p->pc[19],0,&word) || !branch(p->pc[19],p->pc[20],1,&word))return IVN_UNSUPPORTED;
    return IVN_OK;
}
/* These expected words/masks are fixed templates, not decoded descriptor input. */
static IvnArmSite expected(const StatusRouteProfile* p,unsigned i) {
    IvnArmSite s={p->pc[i],0,0,0,0,IVNA_DATA,0,p->function[i],0};
    switch(i) {
    case 0:literal(s.pc,p->literal_pc[0],1,&s.word);s.kind=IVNA_LOAD;s.writes=2;break;
    case 1:s.word=0xe3a00000|(p->caller_rotate4<<8)|p->caller_imm8;s.writes=1;break;
    case 2:s.word=0xe3a02000;s.writes=4;break;
    case 3:case 12:case 19:branch(s.pc,p->pc[i+1],1,&s.word);s.kind=IVNA_CALL;s.reads=0x2000;s.writes=0x4000;break;
    case 4:literal(s.pc,p->literal_pc[1],12,&s.word);s.kind=IVNA_LOAD;s.writes=0x1000;break;
    case 5:s.word=0xe3a03000;s.writes=8;break;
    case 6:s.word=0xe12fff1c;s.reads=0x3000;s.kind=IVNA_TAIL;break;
    case 7:case 13:s.register_list=i==7?p->outer_save:p->nested_save;s.word=0xe92d0000|s.register_list;
        s.kind=IVNA_SAVE_BLOCK;s.reads=s.writes=0x2000;break;
    case 8:case 9:case 10:case 11: {
        unsigned r=i-8,source=p->body_source[r];s.word=0xe1a00000|(p->body_destination[r]<<12)|source;
        s.reads=1u<<source;s.writes=1u<<p->body_destination[r];break; }
    case 14:case 15:case 16:case 17: {
        unsigned r=i-14,source=p->nested_source[r];s.word=(source==3?0xe1b00000u:0xe1a00000u)|(p->nested_destination[r]<<12)|source;
        s.reads=1u<<source;s.writes=1u<<p->nested_destination[r];break; }
    case 18:branch(s.pc,p->pc[19],0,&s.word);s.word&=0x0fffffffu;
        s.kind=IVNA_BRANCH;s.flags_required=IVN_Z;break;
    case 20:s.word=0xe10f0000;s.writes=1;s.flags_required=IVN_FLAGS;s.kind=IVNA_MRS;break;
    case 21:s.word=0xe3801080;s.reads=1;s.writes=2;break;
    case 22:s.word=0xe121f001;s.reads=2;s.kind=IVNA_MSR;break;
    case 23:s.word=0xe2000080;s.reads=1;s.writes=1;break;
    case 24:s.word=0xe12fff1e;s.reads=0x6000;s.kind=IVNA_RETURN;break;
    }
    return s;
}
static IvnResult span(const IvnWorld* w,unsigned cpu,uint32_t address,uint32_t size,
                     unsigned permission,unsigned known,uint32_t* physical) {
    if(!size || (uint64_t)address+size>UINT64_C(0x100000000))return IVN_MEMORY;
    const IvnMap* map=NULL;
    for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==cpu && address>=w->maps[i].guest &&
        (uint64_t)address+size<=(uint64_t)w->maps[i].guest+w->maps[i].size) {
        if(map)return IVN_MEMORY;map=w->maps+i;
    }
    if(!map || (map->permissions&permission)!=permission)return IVN_MEMORY;
    *physical=map->physical+address-map->guest;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=w->regions+i;
        if(*physical<r->physical || (uint64_t)*physical+size>(uint64_t)r->physical+r->size)continue;
        unsigned offset=*physical-r->physical;
        for(unsigned j=0;j<size;++j) {
            /* Literal reads preserve either R or RW backing. Executed code and
             * save bytes retain exact RX/RW requirements. Never accept W-only
             * or executable literal aliases as a readable-data declaration. */
            if(permission==IVN_R) {
                if(r->permissions[offset+j]!=IVN_R && r->permissions[offset+j]!=(IVN_R|IVN_W))return IVN_MEMORY;
            } else if(permission && r->permissions[offset+j]!=permission)return IVN_MEMORY;
            if(r->state[offset+j]>IVN_SCRATCH)return IVN_INVALID;
            if(known && r->state[offset+j]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
        }
        return IVN_OK;
    }
    return IVN_MEMORY;
}
static IvnResult word(const IvnWorld* w,unsigned cpu,uint32_t pc,uint32_t value,unsigned permission) {
    uint32_t physical;IvnResult z=span(w,cpu,pc,4,permission,1,&physical);if(z!=IVN_OK)return z;
    for(size_t i=0;i<w->region_count;++i)if(physical>=w->regions[i].physical &&
        (uint64_t)physical+4<=(uint64_t)w->regions[i].physical+w->regions[i].size) {
        uint32_t got=0;for(unsigned j=0;j<4;++j)got|=(uint32_t)w->regions[i].bytes[physical-w->regions[i].physical+j]<<(8*j);
        return got==value?IVN_OK:IVN_MEMORY;
    }
    return IVN_MEMORY;
}
static int target(const IvnWorld* w,unsigned cpu,uint32_t pc,unsigned thumb) {
    unsigned n=0;for(size_t i=0;i<w->target_count;++i)if(w->targets[i].cpu==cpu && w->targets[i].pc==pc &&
        w->targets[i].thumb==thumb && w->targets[i].mode==31)++n;return n==1;
}
static int same_target(const IvnTarget* a,const IvnTarget* b) {
    return a->cpu==b->cpu && a->pc==b->pc && a->thumb==b->thumb && a->mode==b->mode;
}
static int route_target(const StatusRouteProfile* p,const IvnTarget* t) {
    if(t->mode!=31)return 0;
    if(t->cpu==1 && t->thumb==1)return t->pc==p->peer_pc || t->pc==p->peer_pc+2;
    if(t->cpu || t->thumb)return 0;
    for(unsigned i=0;i<p->variant;++i)if(t->pc==p->pc[i])return 1;
    for(unsigned i=0;i<(p->variant==23?4u:3u);++i)if(t->pc==p->stop[i])return 1;
    return 0;
}
static IvnResult exact_targets(const IvnWorld* w,const StatusRouteProfile* p,const StatusRouteOriginTargets* origin) {
    for(size_t i=0;i<origin->count;++i) {
        const IvnTarget* t=origin->targets+i;
        if(t->cpu>1 || t->thumb>1 || (t->mode!=31 && t->mode!=18 && t->mode!=19) ||
           (t->pc&(t->thumb?1u:3u)))return IVN_UNSUPPORTED;
        for(size_t j=0;j<i;++j)if(same_target(t,origin->targets+j))return IVN_INVALID;
        unsigned matches=0;for(size_t j=0;j<w->target_count;++j)matches+=same_target(t,w->targets+j);
        if(matches!=1)return IVN_UNSUPPORTED;
    }
    for(size_t i=0;i<w->target_count;++i) {
        const IvnTarget* t=w->targets+i;
        unsigned accepted=(unsigned)route_target(p,t);
        for(size_t j=0;j<origin->count;++j)accepted|=(unsigned)same_target(t,origin->targets+j);
        if(!accepted)return IVN_UNSUPPORTED;
    }
    return IVN_OK;
}
static IvnResult older_stack(const IvnWorld* w,uint32_t low,uint32_t high,uint32_t saves) {
    uint64_t cursor=low;
    while(cursor<high) {
        const IvnMap* found=NULL;
        for(size_t i=0;i<w->map_count;++i)if(!w->maps[i].cpu && cursor>=w->maps[i].guest &&
            cursor<(uint64_t)w->maps[i].guest+w->maps[i].size) { if(found)return IVN_MEMORY;found=w->maps+i; }
        if(!found)return IVN_MEMORY;
        uint64_t end=(uint64_t)found->guest+found->size;if(end>high)end=high;
        uint32_t physical=(uint32_t)(found->physical+cursor-found->guest);
        if(intersects(saves,56,physical,(uint32_t)(end-cursor)))return IVN_MEMORY;cursor=end;
    }
    return IVN_OK;
}
IvnResult status_route_descriptor_preflight(const IvnStateCopy* a,const IvnArmBridge* b,
    const StatusRouteProfile* p,const StatusRouteOriginTargets* origin,uint32_t mask) {
    if(!a || !b || !p || !origin)return IVN_INVALID;
    IvnResult z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    const IvnWorld* w=&a->world;const IvaliceNativeCpuContext* c=w->cpu;
    z=ivn_journal_reserve(&a->journal,w,0);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p,sizeof(*p),w,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(b,sizeof(*b),w,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(origin,sizeof(*origin),w,&a->journal);if(z!=IVN_OK)return z;
    if(host_overlap(p,sizeof(*p),b,sizeof(*b)) || host_overlap(origin,sizeof(*origin),p,sizeof(*p)) ||
       host_overlap(origin,sizeof(*origin),b,sizeof(*b)))return IVN_INVALID;
    if(origin->count>65536 || origin->count>SIZE_MAX/sizeof(IvnTarget))return IVN_INVALID;
    size_t origin_size=origin->count*sizeof(IvnTarget);
    if(origin_size) {
        z=ivn_state_storage_separate(origin->targets,origin_size,w,&a->journal);if(z!=IVN_OK)return z;
        if(host_overlap(origin->targets,origin_size,p,sizeof(*p)) || host_overlap(origin->targets,origin_size,b,sizeof(*b)) ||
           host_overlap(origin->targets,origin_size,origin,sizeof(*origin)))return IVN_INVALID;
    }
    z=status_route_profile_validate(p);if(z!=IVN_OK)return z;
    unsigned count=p->variant,stops=count==23?4u:3u,site_count=count+stops,events=count==23?4u:5u;
    z=ivn_journal_reserve(&a->journal,w,events);if(z!=IVN_OK)return z;
    if(b->world!=w || mask!=255 || b->bank[0].cpu || b->bank[1].cpu!=1 ||
       b->bank[0].compiled_cpu!=p->compiled_cpu[0] || b->bank[1].compiled_cpu!=p->compiled_cpu[1] ||
       p->compiled_cpu[0]()!=0 || p->compiled_cpu[1]()!=1 ||
       b->bank[0].site_count!=site_count || b->bank[0].edge_count!=count ||
       b->bank[1].site_count || b->bank[1].edge_count)return IVN_UNSUPPORTED;
    const IvnArmSite* sites=b->bank[0].sites;const IvnArmEdge* edges=b->bank[0].edges;
    z=ivn_state_storage_separate(sites,site_count*sizeof(*sites),w,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(edges,count*sizeof(*edges),w,&a->journal);if(z!=IVN_OK)return z;
    size_t site_size=site_count*sizeof(*sites),edge_size=count*sizeof(*edges);
    if(host_overlap(sites,site_size,edges,edge_size) ||
       host_overlap(sites,site_size,p,sizeof(*p)) || host_overlap(edges,edge_size,p,sizeof(*p)) ||
       host_overlap(sites,site_size,b,sizeof(*b)) || host_overlap(edges,edge_size,b,sizeof(*b)) ||
       host_overlap(sites,site_size,origin,sizeof(*origin)) || host_overlap(edges,edge_size,origin,sizeof(*origin)) ||
       host_overlap(sites,site_size,origin->targets,origin_size) || host_overlap(edges,edge_size,origin->targets,origin_size))return IVN_INVALID;
    z=exact_targets(w,p,origin);if(z!=IVN_OK)return z;
    if(c->r[15]!=p->pc[0] || (c->cpsr&63)!=31 || !(c->cpsr&128) || c->blocked || c->halted ||
       c->deadline || w->event_count || w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
    uint32_t known=0xe000u|p->outer_save|(p->nested_save&0x0ff0u);
    if(c->flags_known!=IVN_FLAGS || (c->known&known)!=known)return IVN_UNKNOWN_VALUE;
    if(c->depth!=3 || c->frame_limit<c->depth+3)return IVN_LIMIT;
    if(c->step_limit-c->steps<count || c->memory_limit-c->memory_ops<16 ||
       w->time_limit-w->now<count || w->turn_limit-w->turns<count || !w->cpu[1].blocked ||
       w->cpu[1].deadline<=w->now || w->cpu[1].deadline-w->now<=count)return IVN_LIMIT;
    const IvnPortDelayPending* pending=&w->port_pending;const IvaliceNativeCpuContext* peer=w->cpu+1;
    if(!pending->active || !w->port_delay.version || peer->r[15]!=w->port_delay.pc ||
       peer->continuation!=w->port_delay.pc+2 || (peer->known&0xe000)!=0xe000 || peer->depth!=pending->depth ||
       peer->r[13]!=pending->sp || peer->r[14]!=pending->lr || (peer->cpsr&255)!=pending->control ||
       memcmp(peer->frames,pending->frames,peer->depth*sizeof(IvnFrame)))return IVN_RETURN;
    if(w->port_delay.pc!=p->peer_pc || !target(w,1,p->peer_pc,1) || !target(w,1,p->peer_pc+2,1))return IVN_UNSUPPORTED;
    z=word(w,1,p->peer_pc,0x4770df03,IVN_R|IVN_X);if(z!=IVN_OK)return z;
    uint32_t stack_pointer=c->r[13],stack;
    if(stack_pointer<56 || stack_pointer-56<c->banks[0].low || stack_pointer>c->banks[0].high)return IVN_MEMORY;
    z=span(w,0,stack_pointer-56,56,IVN_R|IVN_W,0,&stack);if(z!=IVN_OK)return z;
    z=older_stack(w,stack_pointer,c->banks[0].high,stack);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<c->depth;++i)if(c->frames[i].cpu || c->frames[i].mode!=31 ||
        (c->frames[i].tag&3u) || c->frames[i].sp<stack_pointer || c->frames[i].sp>c->banks[0].high)return IVN_RETURN;
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned bank=cpu?0:1;bank<3;++bank) {
        const IvnBank* q=w->cpu[cpu].banks+bank;uint32_t physical;
        /* native_sync_harness declares unavailable inactive banks as [0,4),
         * known0/SPSR-known0. Their raw values are preservation witnesses,
         * never addresses consumed by this System-only route. Do not require
         * fictitious address0 backing. Every other bank retains full checks. */
        if(bank && !q->known && !q->spsr_known && !q->low && q->high==4)continue;
        z=span(w,cpu,q->low,q->high-q->low,0,0,&physical);if(z!=IVN_OK)return z;
        if(intersects(stack,56,physical,q->high-q->low))return IVN_MEMORY;
    }
    for(unsigned i=0;i<count;++i) {
        IvnArmSite e=expected(p,i);const IvnArmSite* s=sites+i;
        uint32_t next=i==count-1?p->stop[3]:p->pc[i+1];
        if(s->pc!=e.pc || s->word!=e.word || s->reads!=e.reads || s->writes!=e.writes ||
           s->flags_required!=e.flags_required || s->kind!=e.kind || s->register_list!=e.register_list ||
           s->fn!=e.fn || s->thumb || edges[i].from!=e.pc || edges[i].to!=next || !target(w,0,e.pc,0))return IVN_UNSUPPORTED;
        z=word(w,0,e.pc,e.word,IVN_R|IVN_X);if(z!=IVN_OK)return z;
        uint32_t physical;z=span(w,0,e.pc,4,IVN_R|IVN_X,1,&physical);if(z!=IVN_OK)return z;
        if(intersects(stack,56,physical,4))return IVN_MEMORY;
    }
    for(unsigned i=0;i<stops;++i) {
        const IvnArmSite* s=sites+count+i;
        if(s->pc!=p->stop[i] || s->word!=p->stop_word[i] || s->fn || s->kind!=IVNA_DATA || s->thumb ||
           s->reads || s->writes || s->flags_required || s->register_list || !target(w,0,p->stop[i],0))return IVN_UNSUPPORTED;
        z=word(w,0,p->stop[i],p->stop_word[i],IVN_R|IVN_X);if(z!=IVN_OK)return z;
    }
    for(unsigned i=0;i<2;++i) {
        z=word(w,0,p->literal_pc[i],p->literal_value[i],IVN_R);if(z!=IVN_OK)return z;
        uint32_t physical;z=span(w,0,p->literal_pc[i],4,IVN_R,1,&physical);if(z!=IVN_OK)return z;
        if(intersects(stack,56,physical,4))return IVN_MEMORY;
    }
    return IVN_OK;
}
