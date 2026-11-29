#include "ivalice_native_record_clear.h"
#include <stdlib.h>
#include <string.h>

typedef struct Span { size_t region;uint32_t offset,physical,size; } Span;
static int overlap(const void* a,size_t n,const void* b,size_t m) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n>UINTPTR_MAX-x || m>UINTPTR_MAX-y || (n && m && x<y+m && y<x+n);
}
static int hit(Span a,Span b) {
    return (uint64_t)a.physical<b.physical+(uint64_t)b.size &&
           (uint64_t)b.physical<a.physical+(uint64_t)a.size;
}
/* Resolve only; no bus read/write, instruction charge, predicate or CPU step. */
static IvnResult locate(const IvnWorld* w,unsigned cpu,uint32_t address,uint32_t size,
                        unsigned permissions,unsigned known,unsigned exact,Span* out) {
    if(!size || (uint64_t)address+size>UINT64_C(0x100000000))return IVN_MEMORY;
    unsigned found=0;uint64_t physical=0;
    for(size_t i=0;i<w->map_count;++i) {
        const IvnMap* m=w->maps+i;
        if(m->cpu==cpu && address>=m->guest && (uint64_t)address+size<=(uint64_t)m->guest+m->size) {
            if((m->permissions&permissions)!=permissions)return IVN_MEMORY;
            physical=(uint64_t)m->physical+address-m->guest;++found;
        }
    }
    if(found!=1 || physical+size>UINT64_C(0x100000000))return IVN_MEMORY;
    found=0;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=w->regions+i;
        if(physical<r->physical || physical+size>(uint64_t)r->physical+r->size)continue;
        ++found;*out=(Span){i,(uint32_t)(physical-r->physical),(uint32_t)physical,size};
    }
    if(found!=1)return IVN_MEMORY;
    const IvnRegion* r=w->regions+out->region;
    if(permissions || known || exact)for(uint32_t i=0;i<size;++i) {
        unsigned mask=r->permissions[out->offset+i];
        if(mask&~7u || r->state[out->offset+i]>IVN_SCRATCH)return IVN_INVALID;
        if((mask&permissions)!=permissions || (exact && mask!=exact) ||
           ((permissions&IVN_W) && (mask&IVN_X)))return IVN_MEMORY;
        if(known && r->state[out->offset+i]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
    }
    return IVN_OK;
}
static uint32_t value(const IvnWorld* w,Span a) {
    uint32_t v=0;for(uint32_t i=0;i<a.size;++i)v|=(uint32_t)w->regions[a.region].bytes[a.offset+i]<<(8*i);return v;
}
static int target_equal(const IvnTarget* a,const IvnTarget* b) {
    return a->cpu==b->cpu && a->pc==b->pc && a->thumb==b->thumb && a->mode==b->mode;
}
static int event_equal(const IvnEvent* a,const IvnEvent* b) {
    return a->kind==b->kind && a->cpu==b->cpu && a->pc==b->pc && a->a==b->a && a->b==b->b && a->time==b->time;
}
static IvnResult copy_full(IvnStateCopy* out,const IvnWorld* w,const IvnEventJournal* j) {
    IvnResult z=ivn_state_copy(out,w,j);
    if(z==IVN_OK)memcpy(out->events,j->events,j->capacity*sizeof(IvnEvent));
    return z;
}
static IvnResult equal_full(const IvnWorld* a,const IvnEventJournal* aj,const IvnWorld* b,const IvnEventJournal* bj) {
    IvnResult z=ivn_state_equal(a,aj,b,bj);if(z!=IVN_OK)return z;
    for(size_t i=0;i<aj->capacity;++i)if(!event_equal(aj->events+i,bj->events+i))return IVN_INVALID;
    for(unsigned i=0;i<IVN_MAX_EVENTS;++i)if(!event_equal(a->events+i,b->events+i))return IVN_INVALID;
    return IVN_OK;
}
static int digest(const char* s) {
    if(!s)return 0;
    for(unsigned i=0;i<64;++i)if(!((s[i]>='0' && s[i]<='9') || (s[i]>='a' && s[i]<='f')))return 0;
    return !s[64];
}
static int rule_valid(IvnClearValue r) {
    return (r.kind==IVNC_INPUT && r.reg<16 && !r.value) ||
           (r.kind==IVNC_CONSTANT && !r.reg) ||
           (r.kind==IVNC_STACK && r.reg==13 && r.value==24);
}
static uint32_t rule(const IvnClearValue* r,const IvaliceNativeCpuContext* h) {
    return r->kind==IVNC_INPUT?h->r[r->reg]:r->kind==IVNC_STACK?h->r[13]-24:r->value;
}
static int constant(IvnClearValue r,uint32_t x) {return r.kind==IVNC_CONSTANT && !r.reg && r.value==x;}
static int input(IvnClearValue r,unsigned n) {return r.kind==IVNC_INPUT && r.reg==n && !r.value;}
static IvnResult metadata(const IvnClearSpec* p) {
    if(p->version!=1 || p->case_index>1 || p->first>1 || p->fixture>3 ||
       (p->quantum!=1 && p->quantum!=2 && p->quantum!=4) || p->count<8 || p->count>64 ||
       p->identifier_reg>=13 || p->callback_reg>=13 || p->identifier_reg==p->callback_reg ||
       !p->max_steps || p->max_steps>64 || p->max_data>32 || !p->max_ticks || p->max_ticks>64 ||
       !p->max_turns || p->max_turns>64 || p->max_events>8 ||
       p->path[0].pc>UINT32_MAX-4 || p->stop_pc!=p->path[0].pc+4 || (p->stop_pc&3) ||
       p->old_target_count==0 || p->old_target_count>1024 || p->new_target_count<p->old_target_count || p->new_target_count>1024)return IVN_INVALID;
    uint32_t data=0,events=0;
    for(unsigned i=0;i<p->count;++i) {
        if((p->path[i].pc&3) || p->path[i].pc==p->stop_pc || p->path[i].data_ops>6 || p->path[i].events>1)return IVN_INVALID;
        for(unsigned j=0;j<i;++j)if(p->path[j].pc==p->path[i].pc)return IVN_INVALID;
        data+=p->path[i].data_ops;events+=p->path[i].events;
    }
    if(data!=16 || events!=7)return IVN_INVALID;
    static const unsigned kind[7]={IVN_CALL,IVN_TAIL,IVN_CALL,IVN_RETURNED,IVN_CALL,IVN_RETURNED,IVN_RETURNED};
    uint64_t last=0;
    for(unsigned i=0;i<7;++i) {
        const IvnEvent* e=p->events+i;
        if(e->cpu || e->kind!=kind[i] || e->time>=p->count || (i && e->time<=last) ||
           e->pc!=p->path[e->time].pc || !p->path[e->time].events)return IVN_INVALID;
        last=e->time;
    }
    if(p->events[0].time || p->events[0].b!=p->stop_pc || p->events[0].a!=p->path[1].pc ||
       p->events[1].b || p->events[2].b!=p->events[2].pc+4 || p->events[4].b!=p->events[4].pc+4 ||
       p->events[3].a!=p->events[2].b || p->events[5].a!=p->events[4].b ||
       p->events[3].b!=5 || p->events[5].b!=5 || p->events[6].b!=4 ||
       p->events[6].a!=p->stop_pc || p->events[6].time!=p->count-1)return IVN_INVALID;
    static const unsigned event_index[6]={0,2,3,4,5,6},depth[6]={4,5,4,5,4,3},frames[6]={1,2,2,3,3,3};
    for(unsigned i=0;i<6;++i) {
        const IvnClearPoint* a=p->points+i;
        if(a->retired!=p->events[event_index[i]].time+1 || a->depth!=depth[i] || a->frames!=frames[i] ||
           a->entry_flags!=(unsigned)(i==0) || (a->entry_flags && a->cpsr) || (!a->entry_flags && a->cpsr!=0x600000dfu))return IVN_INVALID;
        unsigned n=0;for(unsigned j=0;j<a->retired;++j)n+=p->path[j].data_ops;
        if(a->data!=n)return IVN_INVALID;
        for(unsigned r=0;r<16;++r)if(!rule_valid(a->r[r]))return IVN_INVALID;
        if((i==0 || i==5)?!input(a->r[13],13):a->r[13].kind!=IVNC_STACK)return IVN_INVALID;
        uint32_t pc=i==0?p->events[0].a:i==1?p->events[2].a:i==2?p->events[3].a:
                    i==3?p->events[4].a:i==4?p->events[5].a:p->stop_pc;
        uint32_t lr=i==0?p->stop_pc:i<3?p->events[2].b:p->events[4].b;
        if(!constant(a->r[15],pc) || !constant(a->r[14],lr))return IVN_INVALID;
    }
    if(!constant(p->points[5].r[0],0))return IVN_INVALID;
    for(unsigned i=0;i<6;++i)if(p->saved[i]>14 || p->saved[i]==13 || (i && p->saved[i]<=p->saved[i-1]) ||
        !rule_valid(p->saved_words[i]) || p->saved_words[i].kind==IVNC_STACK)return IVN_INVALID;
    if(p->saved[5]!=14 || !constant(p->saved_words[5],p->stop_pc) || p->stores[0].width+p->stores[1].width!=6 ||
       !((p->stores[0].width==2 && p->stores[1].width==4) || (p->stores[0].width==4 && p->stores[1].width==2)))return IVN_INVALID;
    for(unsigned c=0;c<2;++c)if(!digest(p->bank_sha256[c]) || !digest(p->site_sha256[c]) ||
       !p->site_count[c] || p->site_count[c]>1024 || !p->edge_count[c] || p->edge_count[c]>4096)return IVN_INVALID;
    return IVN_OK;
}
static IvnResult tables(const IvnWorld* w,const IvnEventJournal* j,const IvnArmBridge* b,const IvnClearSpec* p,unsigned admitted) {
    IvnResult z=ivn_state_storage_separate(p->old_targets,p->old_target_count*sizeof(IvnTarget),w,j);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->new_targets,p->new_target_count*sizeof(IvnTarget),w,j);if(z!=IVN_OK)return z;
    for(size_t i=0;i<p->old_target_count;++i)if(!target_equal(p->old_targets+i,p->new_targets+i))return IVN_INVALID;
    for(size_t i=0;i<p->new_target_count;++i) {
        const IvnTarget* t=p->new_targets+i;
        if(t->cpu>1 || t->thumb>1 || t->mode!=31 || (t->pc&(t->thumb?1u:3u)))return IVN_INVALID;
        for(size_t k=0;k<i;++k)if(target_equal(t,p->new_targets+k))return IVN_INVALID;
    }
    const IvnTarget* expected=admitted?p->new_targets:p->old_targets;
    size_t count=admitted?p->new_target_count:p->old_target_count;
    if(w->target_count!=count)return IVN_INVALID;
    for(size_t i=0;i<count;++i)if(!target_equal(w->targets+i,expected+i))return IVN_INVALID;
    for(unsigned c=0;c<2;++c) {
        const IvnArmBank* a=b->bank+c;
        if(a->cpu!=c || !a->compiled_cpu || a->compiled_cpu()!=c ||
           a->site_count!=p->site_count[c] || a->edge_count!=p->edge_count[c] ||
           !b->compiled_bank_sha256[c] || !b->compiled_site_sha256[c])return IVN_UNSUPPORTED;
        z=ivn_state_storage_separate(a->sites,a->site_count*sizeof(IvnArmSite),w,j);if(z!=IVN_OK)return z;
        z=ivn_state_storage_separate(a->edges,a->edge_count*sizeof(IvnArmEdge),w,j);if(z!=IVN_OK)return z;
        const char *bank=b->compiled_bank_sha256[c](),*site=b->compiled_site_sha256[c]();
        if(!digest(bank) || !digest(site) || strcmp(bank,p->bank_sha256[c]) || strcmp(site,p->site_sha256[c]))return IVN_INVALID;
    }
    for(unsigned i=0;i<=p->count;++i) {
        uint32_t pc=i==p->count?p->stop_pc:p->path[i].pc,word=i==p->count?p->stop_word:p->path[i].word;
        unsigned sites=0,targets=0;
        for(size_t k=0;k<b->bank[0].site_count;++k)if(b->bank[0].sites[k].pc==pc) {
            const IvnArmSite* s=b->bank[0].sites+k;
            if(s->word!=word || s->thumb || (i<p->count && !s->fn))return IVN_INVALID;++sites;
        }
        for(size_t k=0;k<p->new_target_count;++k)if(!p->new_targets[k].cpu &&
            p->new_targets[k].pc==pc && !p->new_targets[k].thumb)++targets;
        if(sites!=1 || targets!=1)return IVN_INVALID;
    }
    return IVN_OK;
}
IvnResult ivn_clear_preflight(const IvnStateCopy* actual,const IvnArmBridge* b,const IvnClearSpec* p,unsigned admitted) {
    if(!actual || !b || !p || admitted>1)return IVN_INVALID;
    if(overlap(p,sizeof(*p),actual,sizeof(*actual)) || overlap(p,sizeof(*p),b,sizeof(*b)))return IVN_INVALID;
    const IvnWorld* w=&actual->world;const IvnEventJournal* j=&actual->journal;
    IvnResult z=ivn_state_guards(actual);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p,sizeof(*p),w,j);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(b,sizeof(*b),w,j);if(z!=IVN_OK)return z;
    z=metadata(p);if(z!=IVN_OK)return z;
    if(b->world!=w || j->capacity!=512 || w->event_count || w->event_limit!=IVN_MAX_EVENTS ||
       w->now!=p->entry.now || w->turns!=p->entry.turns || j->count!=p->entry.history ||
       w->next_cpu!=p->entry.next || w->remaining!=p->entry.remaining ||
       w->quantum[0]!=p->quantum || w->quantum[1]!=p->quantum ||
       w->time_limit!=p->entry.time_limit || w->turn_limit!=p->entry.turn_limit ||
       w->cpu[1].deadline!=p->entry.deadline || !w->port_pending.active ||
       !w->cpu[1].blocked || w->cpu[1].halted || w->cpu[0].blocked || w->cpu[0].halted || w->cpu[0].deadline ||
       w->cpu[0].known!=0xffff || w->cpu[0].depth!=3 || w->cpu[1].depth!=3 || w->cpu[0].frame_limit<5 ||
       (w->cpu[0].cpsr&0x0fffffffu)!=0xdf || w->cpu[0].flags_known!=p->entry.flags_known ||
       ((w->cpu[0].cpsr^p->entry.cpsr)&(0x0fffffffu|p->entry.flags_known)) ||
       w->cpu[0].r[15]!=p->path[0].pc || w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
    for(unsigned r=0;r<16;++r)if(w->cpu[0].r[r]!=p->entry.r[r])return IVN_INVALID;
    const IvnPortDelayPending* pending=&w->port_pending;const IvaliceNativeCpuContext* peer=w->cpu+1;
    if(pending->depth!=3 || (peer->known&0xe000u)!=0xe000u || peer->r[15]!=w->port_delay.pc ||
       peer->continuation!=w->port_delay.pc+2 || peer->r[13]!=pending->sp || peer->r[14]!=pending->lr ||
       (peer->cpsr&255u)!=pending->control || memcmp(peer->frames,pending->frames,3*sizeof(IvnFrame)))return IVN_RETURN;
    for(unsigned c=0;c<2;++c) {
        const IvaliceNativeCpuContext* a=w->cpu+c;
        if(a->steps!=p->entry.steps[c] || a->memory_ops!=p->entry.memory[c] ||
           a->step_limit!=p->entry.step_limit[c] || a->memory_limit!=p->entry.memory_limit[c] ||
           a->delay_limit!=p->entry.delay_limit[c])return IVN_INVALID;
        for(unsigned i=0;i<a->depth;++i) {
            const IvnFrame* f=a->frames+i;
            /* This restricted continuation admits only the reviewed system-mode
             * live-frame profile. The peer system-bank exclusion below covers
             * every such frame; inactive IRQ/SVC raw banks remain witnesses. */
            if(f->cpu!=c || f->mode!=31 ||
               (f->sp&3u) || f->sp<a->banks[0].low || f->sp>a->banks[0].high)return IVN_RETURN;
        }
    }
    if(p->count>p->max_steps || 16>p->max_data || p->count>p->max_ticks || p->count>p->max_turns || 7>p->max_events ||
       p->count>w->time_limit-w->now || p->count>w->turn_limit-w->turns ||
       p->count>w->cpu[0].step_limit-w->cpu[0].steps || 16>w->cpu[0].memory_limit-w->cpu[0].memory_ops ||
       7>j->capacity-j->count)return IVN_LIMIT;
    if(peer->deadline<=w->now || p->count>=peer->deadline-w->now)return IVN_UNSUPPORTED;
    z=tables(w,j,b,p,admitted);if(z!=IVN_OK)return z;
    if(w->cpu[0].r[13]<24 || (w->cpu[0].r[13]&3u) || w->cpu[0].r[13]-24<w->cpu[0].banks[0].low ||
       w->cpu[0].r[13]>w->cpu[0].banks[0].high || w->cpu[0].r[p->callback_reg])return IVN_MEMORY;
    Span guard,literal,writable[3],code[65],peer_bank;
    if(p->guard_address&1u)return IVN_MEMORY;
    z=locate(w,0,p->guard_address,2,IVN_R,1,0,&guard);if(z!=IVN_OK)return z;
    if(value(w,guard)!=w->cpu[0].r[p->identifier_reg])return IVN_UNSUPPORTED;
    z=locate(w,0,p->literal_address,4,IVN_R,1,0,&literal);if(z!=IVN_OK)return z;
    if((p->literal_address&3u) || value(w,literal)!=p->literal_word)return IVN_MEMORY;
    for(unsigned i=0;i<2;++i) {
        if(p->stores[i].address&(p->stores[i].width-1))return IVN_MEMORY;
        z=locate(w,0,p->stores[i].address,p->stores[i].width,IVN_R|IVN_W,0,0,writable+i);if(z!=IVN_OK)return z;
    }
    z=locate(w,0,w->cpu[0].r[13]-24,24,IVN_R|IVN_W,0,0,writable+2);if(z!=IVN_OK)return z;
    z=locate(w,1,peer->banks[0].low,peer->banks[0].high-peer->banks[0].low,0,0,0,&peer_bank);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<3;++i) {
        if(hit(writable[i],literal) || hit(writable[i],peer_bank))return IVN_MEMORY;
        for(unsigned k=0;k<i;++k)if(hit(writable[i],writable[k]))return IVN_MEMORY;
    }
    for(unsigned i=0;i<=p->count;++i) {
        uint32_t pc=i==p->count?p->stop_pc:p->path[i].pc,word=i==p->count?p->stop_word:p->path[i].word;
        z=locate(w,0,pc,4,IVN_R,1,admitted?IVN_R|IVN_X:0,code+i);if(z!=IVN_OK)return z;
        if(value(w,code[i])!=word || hit(code[i],literal))return IVN_MEMORY;
        for(unsigned k=0;k<i;++k)if(hit(code[i],code[k]))return IVN_MEMORY;
        for(unsigned k=0;k<3;++k)if(hit(code[i],writable[k]))return IVN_MEMORY;
    }
    for(unsigned c=0;c<2;++c)for(size_t i=0;i<b->bank[c].site_count;++i) {
        const IvnArmSite* s=b->bank[c].sites+i;Span a;
        z=locate(w,c,s->pc,s->thumb?2:4,0,0,0,&a);if(z!=IVN_OK)return z;
        for(unsigned k=0;k<3;++k)if(hit(a,writable[k]))return IVN_MEMORY;
    }
    return IVN_OK;
}
static IvnResult targets(IvnStateCopy* a,const IvnClearSpec* p) {
    IvnTarget* t=malloc(p->new_target_count*sizeof(*t));if(!t)return IVN_LIMIT;
    memcpy(t,p->new_targets,p->new_target_count*sizeof(*t));free(a->targets);
    a->targets=t;a->world.targets=t;a->target_count=a->world.target_count=p->new_target_count;return IVN_OK;
}
static IvnResult seal(IvnWorld* w,const IvnClearSpec* p) {
    for(unsigned i=0;i<=p->count;++i) {
        Span a;IvnResult z=locate(w,0,i==p->count?p->stop_pc:p->path[i].pc,4,IVN_R,1,0,&a);if(z!=IVN_OK)return z;
        memset(w->regions[a.region].permissions+a.offset,IVN_R|IVN_X,4);
    }
    return IVN_OK;
}
IvnResult ivn_clear_admit(IvnStateCopy* actual,IvnArmBridge* b,const IvnClearSpec* p) {
    IvnResult z=ivn_clear_preflight(actual,b,p,0);if(z!=IVN_OK)return z;
    IvnStateCopy delta={0};z=copy_full(&delta,&actual->world,&actual->journal);if(z!=IVN_OK)return z;
    z=targets(&delta,p);if(z==IVN_OK)z=seal(&delta.world,p);
    if(z==IVN_OK)z=targets(actual,p); /* Allocation finishes before permission writes. */
    if(z==IVN_OK)z=seal(&actual->world,p);
    if(z==IVN_OK)z=equal_full(&actual->world,&actual->journal,&delta.world,&delta.journal);
    ivn_state_release(&delta);return z;
}
static void point(IvaliceNativeCpuContext* out,const IvaliceNativeCpuContext* h,const IvnClearSpec* p,unsigned n) {
    const IvnClearPoint* a=p->points+n;*out=*h;
    for(unsigned r=0;r<16;++r)out->r[r]=rule(a->r+r,h);
    out->known=0xffff;out->depth=a->depth;out->steps+=a->retired;out->memory_ops+=a->data;
    if(!a->entry_flags){out->cpsr=a->cpsr;out->flags_known=IVN_FLAGS;}
    out->frames[3]=(IvnFrame){0,p->stop_pc,31,h->r[13]};
    if(a->frames>=2)out->frames[4]=(IvnFrame){0,p->events[a->frames==2?2:4].b,31,h->r[13]-24};
}
static IvnResult patch(IvnWorld* w,uint32_t address,uint32_t size,uint32_t v) {
    Span a;IvnResult z=locate(w,0,address,size,IVN_R|IVN_W,0,0,&a);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<size;++i){w->regions[a.region].bytes[a.offset+i]=(uint8_t)(v>>(i*8));w->regions[a.region].state[a.offset+i]=IVN_KNOWN;}
    return IVN_OK;
}
IvnResult ivn_clear_prepare(const IvnStateCopy* actual,const IvnArmBridge* b,const IvnClearSpec* p,IvnClearPrepared* out) {
    if(!actual || !out || !b || !p)return IVN_INVALID;
    if(overlap(out,sizeof(*out),actual,sizeof(*actual)) || overlap(out,sizeof(*out),p,sizeof(*p)) ||
       overlap(out,sizeof(*out),b,sizeof(*b)))return IVN_INVALID;
    IvnResult z=ivn_state_storage_separate(out,sizeof(*out),&actual->world,&actual->journal);if(z!=IVN_OK)return z;
    if(out->spec || out->origin.events || out->after.events || out->origin.regions || out->after.regions ||
       out->origin.maps || out->after.maps || out->origin.targets || out->after.targets ||
       out->origin.allocations || out->after.allocations || out->origin.sizes || out->after.sizes ||
       out->origin.count || out->after.count || out->origin.map_count || out->after.map_count ||
       out->origin.target_count || out->after.target_count || out->origin.journal_capacity || out->after.journal_capacity)return IVN_INVALID;
    z=ivn_clear_preflight(actual,b,p,1);if(z!=IVN_OK)return z;
    if(overlap(out,sizeof(*out),p->old_targets,p->old_target_count*sizeof(IvnTarget)) ||
       overlap(out,sizeof(*out),p->new_targets,p->new_target_count*sizeof(IvnTarget)))return IVN_INVALID;
    for(unsigned c=0;c<2;++c)if(overlap(out,sizeof(*out),b->bank[c].sites,b->bank[c].site_count*sizeof(IvnArmSite)) ||
       overlap(out,sizeof(*out),b->bank[c].edges,b->bank[c].edge_count*sizeof(IvnArmEdge)))return IVN_INVALID;
    z=copy_full(&out->origin,&actual->world,&actual->journal);if(z!=IVN_OK)return z;
    z=copy_full(&out->after,&actual->world,&actual->journal);if(z!=IVN_OK){ivn_clear_release(out);return z;}
    const IvnWorld* h=&out->origin.world;IvnWorld* w=&out->after.world;
    point(w->cpu,h->cpu,p,5);
    for(unsigned i=0;i<6 && z==IVN_OK;++i)z=patch(w,h->cpu[0].r[13]-24+4*i,4,rule(p->saved_words+i,h->cpu));
    for(unsigned i=0;i<2 && z==IVN_OK;++i)z=patch(w,p->stores[i].address,p->stores[i].width,0);
    if(z!=IVN_OK){ivn_clear_release(out);return z;}
    unsigned q=w->quantum[0],r=h->next_cpu==0 && h->remaining?h->remaining:q;
    w->remaining=(r+q-(p->count%q))%q;w->next_cpu=0;w->now+=p->count;w->turns+=p->count;
    for(unsigned i=0;i<7;++i){IvnEvent e=p->events[i];e.time+=h->now;out->after.events[out->after.journal.count++]=e;if(i==6)w->events[0]=e;}
    w->event_count=0;
    out->spans[0]=(IvnContinuationSpan){p->literal_address,4,IVN_R,1};
    for(unsigned i=0;i<2;++i)out->spans[i+1]=(IvnContinuationSpan){p->stores[i].address,p->stores[i].width,IVN_R|IVN_W,0};
    out->spans[3]=(IvnContinuationSpan){h->cpu[0].r[13]-24,24,IVN_R|IVN_W,0};
    out->plan=(IvnContinuationPlan){1,p->path[0].pc,p->stop_pc,p->stop_word,p->path,p->count,out->spans,4,
        p->max_steps,p->max_data,p->max_ticks,p->max_turns,p->max_events,&out->after.world,&out->after.journal};
    out->spec=p;return IVN_OK;
}
void ivn_clear_release(IvnClearPrepared* p) {
    if(!p)return;ivn_state_release(&p->origin);ivn_state_release(&p->after);memset(p,0,sizeof(*p));
}
typedef struct Run { IvnClearPrepared* prepared;IvnNativeStep step;void* arg;unsigned cursor,points; } Run;
static IvnResult step(IvnWorld* w,unsigned c,void* arg) {
    Run* x=arg;const IvnClearSpec* p=x->prepared->spec;IvnResult z=x->step(w,c,x->arg);if(z!=IVN_OK)return z;
    ++x->cursor;
    for(unsigned i=0;i<6;++i)if(p->points[i].retired==x->cursor) {
        IvaliceNativeCpuContext expected;point(&expected,x->prepared->origin.world.cpu,p,i);
        if(!ivn_cpu_state_equal(w->cpu,&expected))return IVN_INVALID;++x->points;
    }
    return IVN_OK;
}
IvnResult ivn_clear_run(IvnStateCopy* actual,IvnArmBridge* b,const IvnClearSpec* p,IvnNativeStep native,void* arg) {
    if(!native)return IVN_INVALID;
    IvnResult z=ivn_clear_admit(actual,b,p);if(z!=IVN_OK)return z;
    IvnClearPrepared prepared={0};z=ivn_clear_prepare(actual,b,p,&prepared);if(z!=IVN_OK)return z;
    Run x={&prepared,native,arg,0,0};z=ivn_run_continuation(&actual->world,step,&x,&actual->journal,&prepared.plan);
    if(z==IVN_DONE && (x.cursor!=p->count || x.points!=6))z=IVN_INVALID;
    if(z==IVN_DONE){z=equal_full(&actual->world,&actual->journal,&prepared.after.world,&prepared.after.journal);if(z==IVN_OK)z=ivn_state_guards(actual);if(z==IVN_OK)z=IVN_DONE;}
    ivn_clear_release(&prepared);return z;
}
