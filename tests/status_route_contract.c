/* Source-specific authored guard/oracle. No instruction implementation. */
#include "status_route_contract.h"
#include "ivalice_native_schedule.h"
#include "runtime_arm.h"
#include <string.h>

extern const NdsDispatchEntry g_dispatch_authored_cpu0[];
extern const unsigned g_dispatch_authored_cpu0_len;
const StatusRouteRecord status_route_records[STATUS_ROUTE_COUNT]={
#include "status_route_metadata.inc"
};
const uint32_t status_route_next[STATUS_ROUTE_COUNT]={0x1004,0x1008,0x100c,0x2000,
    0x2004,0x2008,0x3000,0x3004,0x3008,0x300c,0x3010,0x3014,0x4000,
    0x4004,0x4008,0x400c,0x4010,0x4014,0x4100,0x5000,0x5004,0x5008,0x500c};
static const uint32_t stops[4]={0x1010,0x3018,0x4104,0x500c};
static const unsigned data_ops[23]={1,0,0,0,1,0,0,6,0,0,0,0,0,8,0,0,0,0,0,0,0,0,0};
static unsigned event_ops(unsigned i){return i==3 || i==6 || i==12 || i==19;}
void (*status_route_function(uint32_t owner))(void) {
    for(unsigned i=0;i<g_dispatch_authored_cpu0_len;++i)
        if(!g_dispatch_authored_cpu0[i].thumb && g_dispatch_authored_cpu0[i].addr==owner)
            return g_dispatch_authored_cpu0[i].fn;
    return NULL;
}
static int intersects(uint32_t a,uint32_t n,uint32_t b,uint32_t m) {
    return (uint64_t)a<b+(uint64_t)m && (uint64_t)b<a+(uint64_t)n;
}
static IvnResult span(const IvnWorld* w,unsigned cpu,uint32_t a,uint32_t n,
                      unsigned permission,unsigned known,uint32_t* physical) {
    if(!n || (uint64_t)a+n>UINT64_C(0x100000000))return IVN_MEMORY;
    const IvnMap* map=NULL;
    for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==cpu && a>=w->maps[i].guest &&
        (uint64_t)a+n<=(uint64_t)w->maps[i].guest+w->maps[i].size) {
        if(map)return IVN_MEMORY;map=w->maps+i;
    }
    if(!map || (map->permissions&permission)!=permission)return IVN_MEMORY;
    *physical=map->physical+a-map->guest;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=w->regions+i;
        if(*physical<r->physical || (uint64_t)*physical+n>(uint64_t)r->physical+r->size)continue;
        unsigned off=*physical-r->physical;
        for(unsigned j=0;j<n;++j) {
            if(permission && r->permissions[off+j]!=permission)return IVN_MEMORY;
            if(r->state[off+j]>IVN_SCRATCH)return IVN_INVALID;
            if(known && r->state[off+j]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
        }
        return IVN_OK;
    }
    return IVN_MEMORY;
}
static IvnResult older_stack_separate(const IvnWorld* w,uint32_t low,uint32_t high,uint32_t saves) {
    /* Conservatively protect the entire older live System-bank suffix [SP,high).
     * Guest maps may split or relocate it; compare every physical segment, not
     * guest addresses. The new save span itself is one verified affine map. */
    uint64_t cursor=low;
    while(cursor<high) {
        const IvnMap* found=NULL;
        for(size_t i=0;i<w->map_count;++i) {
            const IvnMap* m=w->maps+i;
            if(!m->cpu && cursor>=m->guest && cursor<(uint64_t)m->guest+m->size) {
                if(found)return IVN_MEMORY;found=m;
            }
        }
        if(!found)return IVN_MEMORY;
        uint64_t end=(uint64_t)found->guest+found->size;
        if(end>high)end=high;
        uint32_t physical=(uint32_t)(found->physical+cursor-found->guest);
        if(intersects(saves,56,physical,(uint32_t)(end-cursor)))return IVN_MEMORY;
        cursor=end;
    }
    return IVN_OK;
}
static int target(const IvnWorld* w,unsigned cpu,uint32_t pc,unsigned thumb) {
    unsigned count=0;
    for(size_t i=0;i<w->target_count;++i)if(w->targets[i].cpu==cpu && w->targets[i].pc==pc &&
        w->targets[i].thumb==thumb && w->targets[i].mode==31)++count;
    return count==1;
}
static IvnResult word(const IvnWorld* w,uint32_t pc,uint32_t value,unsigned permission) {
    uint32_t physical;IvnResult z=span(w,0,pc,4,permission,1,&physical);if(z!=IVN_OK)return z;
    for(size_t i=0;i<w->region_count;++i)if(physical>=w->regions[i].physical &&
        (uint64_t)physical+4<=(uint64_t)w->regions[i].physical+w->regions[i].size) {
        uint32_t got=0;for(unsigned j=0;j<4;++j)got|=(uint32_t)w->regions[i].bytes[physical-w->regions[i].physical+j]<<(8*j);
        return got==value?IVN_OK:IVN_MEMORY;
    }
    return IVN_MEMORY;
}
IvnResult status_route_preflight(const IvnStateCopy* a,const IvnArmBridge* b,uint32_t mask) {
    if(!a || !b)return IVN_INVALID;
    IvnResult z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    const IvnWorld* w=&a->world;const IvaliceNativeCpuContext* c=w->cpu;
    z=ivn_journal_reserve(&a->journal,w,4);if(z!=IVN_OK)return z;
    if(b->world!=w || mask!=255 || b->bank[0].cpu || b->bank[1].cpu!=1 ||
       !b->bank[0].compiled_cpu || !b->bank[1].compiled_cpu ||
       b->bank[0].compiled_cpu()!=0 || b->bank[1].compiled_cpu()!=1)return IVN_UNSUPPORTED;
    if(b->bank[0].site_count!=27 || b->bank[0].edge_count!=23)return IVN_UNSUPPORTED;
    z=ivn_state_storage_separate(b,sizeof(*b),w,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(b->bank[0].sites,27*sizeof(IvnArmSite),w,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(b->bank[0].edges,23*sizeof(IvnArmEdge),w,&a->journal);if(z!=IVN_OK)return z;
    if(c->r[15]!=0x1000 || (c->cpsr&63)!=31 || !(c->cpsr&128) || c->blocked || c->halted ||
       c->deadline || w->event_count || w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
    /* Conservative entry restriction: MOVS defines NZ, but cannot invent C/V. */
    if(c->flags_known!=IVN_FLAGS || (c->known&0xe3f0)!=0xe3f0)return IVN_UNKNOWN_VALUE;
    if(c->depth!=3 || c->frame_limit<c->depth+3)return IVN_LIMIT;
    if(c->step_limit-c->steps<23 || c->memory_limit-c->memory_ops<16 ||
       w->time_limit-w->now<23 || w->turn_limit-w->turns<23 ||
       !w->cpu[1].blocked || w->cpu[1].deadline<=w->now || w->cpu[1].deadline-w->now<=23)return IVN_LIMIT;
    const IvnPortDelayPending* p=&w->port_pending;const IvaliceNativeCpuContext* peer=w->cpu+1;
    if(!p->active || !w->port_delay.version || peer->r[15]!=w->port_delay.pc ||
       peer->continuation!=w->port_delay.pc+2 || (peer->known&0xe000)!=0xe000 ||
       peer->depth!=p->depth || peer->r[13]!=p->sp || peer->r[14]!=p->lr ||
       (peer->cpsr&255)!=p->control || memcmp(peer->frames,p->frames,peer->depth*sizeof(IvnFrame)))return IVN_RETURN;
    if(w->port_delay.pc!=0x6000 || !target(w,1,0x6000,1) || !target(w,1,0x6002,1))return IVN_UNSUPPORTED;
    uint32_t service;z=span(w,1,0x6000,4,IVN_R|IVN_X,1,&service);if(z!=IVN_OK)return z;
    unsigned matched=0;
    for(size_t i=0;i<w->region_count;++i)if(service>=w->regions[i].physical &&
        (uint64_t)service+4<=(uint64_t)w->regions[i].physical+w->regions[i].size) {
        const uint8_t* v=w->regions[i].bytes+service-w->regions[i].physical;
        if(v[0]!=3 || v[1]!=0xdf || v[2]!=0x70 || v[3]!=0x47)return IVN_MEMORY;
        ++matched;
    }
    if(matched!=1)return IVN_MEMORY;
    uint32_t s=c->r[13],stack;
    if(s<56 || s-56<c->banks[0].low || s>c->banks[0].high)return IVN_MEMORY;
    z=span(w,0,s-56,56,IVN_R|IVN_W,0,&stack);if(z!=IVN_OK)return z;
    z=older_stack_separate(w,s,c->banks[0].high,stack);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<c->depth;++i)if(c->frames[i].cpu || c->frames[i].mode!=31 ||
        c->frames[i].tag&3 || c->frames[i].sp<s || c->frames[i].sp>c->banks[0].high)return IVN_RETURN;
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned bank=cpu?0:1;bank<3;++bank) {
        const IvnBank* q=w->cpu[cpu].banks+bank;uint32_t phys;
        z=span(w,cpu,q->low,q->high-q->low,0,0,&phys);if(z!=IVN_OK)return z;
        if(intersects(stack,56,phys,q->high-q->low))return IVN_MEMORY;
    }
    for(unsigned i=0;i<23;++i) {
        const StatusRouteRecord* r=status_route_records+i;const IvnArmSite* site=b->bank[0].sites+i;
        if(site->pc!=r->pc || site->word!=r->word || site->reads!=r->reads || site->writes!=r->writes ||
           site->flags_required!=r->flags || site->kind!=r->kind || site->register_list!=r->registers ||
           site->thumb || !site->fn || site->fn!=status_route_function(r->owner) ||
           b->bank[0].edges[i].from!=r->pc || b->bank[0].edges[i].to!=status_route_next[i] ||
           !target(w,0,r->pc,0))return IVN_UNSUPPORTED;
        z=word(w,r->pc,r->word,IVN_R|IVN_X);if(z!=IVN_OK)return z;
        uint32_t phys;z=span(w,0,r->pc,4,IVN_R|IVN_X,1,&phys);if(z!=IVN_OK)return z;
        if(intersects(stack,56,phys,4))return IVN_MEMORY;
    }
    if(status_route_records[5].word!=0xe3a03000 || status_route_records[20].word!=0xe10f0000 ||
       status_route_records[20].flags!=IVN_FLAGS || status_route_records[20].kind!=IVNA_MRS ||
       status_route_records[21].word!=0xe3801080 || status_route_records[22].word!=0xe121f001 ||
       status_route_records[22].kind!=IVNA_MSR)return IVN_UNSUPPORTED;
    for(unsigned i=0;i<4;++i) {
        const IvnArmSite* t=b->bank[0].sites+23+i;
        if(t->pc!=stops[i] || t->word!=0xe1a00000 || t->fn || t->kind!=IVNA_DATA ||
           t->thumb || t->reads || t->writes || t->flags_required || t->register_list || !target(w,0,stops[i],0))return IVN_UNSUPPORTED;
        z=word(w,stops[i],0xe1a00000,IVN_R|IVN_X);if(z!=IVN_OK)return z;
    }
    const uint32_t literals[2][2]={{0x1018,0x24681000},{0x200c,0x3000}};
    for(unsigned i=0;i<2;++i) {
        z=word(w,literals[i][0],literals[i][1],IVN_R);if(z!=IVN_OK)return z;
        uint32_t phys;z=span(w,0,literals[i][0],4,IVN_R,1,&phys);if(z!=IVN_OK)return z;
        if(intersects(stack,56,phys,4))return IVN_MEMORY;
    }
    return IVN_OK;
}
static void put(IvnWorld* w,uint32_t a,uint32_t value) {
    uint32_t physical;/* Preflight has established this fixed writable span. */
    if(span(w,0,a,4,IVN_R|IVN_W,0,&physical)!=IVN_OK)return;
    for(size_t i=0;i<w->region_count;++i)if(physical>=w->regions[i].physical &&
        (uint64_t)physical+4<=(uint64_t)w->regions[i].physical+w->regions[i].size)
        for(unsigned j=0;j<4;++j){unsigned off=physical-w->regions[i].physical+j;
            w->regions[i].bytes[off]=(uint8_t)(value>>(8*j));w->regions[i].state[off]=IVN_KNOWN;}
}
IvnResult status_route_expected(const IvnStateCopy* a,IvnStateCopy* out) {
    IvnResult z=ivn_state_copy(out,&a->world,&a->journal);if(z!=IVN_OK)return z;
    memcpy(out->events,a->events,a->journal.capacity*sizeof(IvnEvent));
    IvnWorld* w=&out->world;const IvaliceNativeCpuContext* h=a->world.cpu;IvaliceNativeCpuContext* c=w->cpu;
    uint32_t sp=h->r[13],psr=(h->cpsr&~(IVN_N|IVN_Z))|IVN_Z;
    const uint32_t first[6]={h->r[4],h->r[5],h->r[6],h->r[7],h->r[8],0x1010};
    const uint32_t second[8]={0,h->r[4],0,0,0x24681000,2,h->r[9],0x3018};
    for(unsigned i=0;i<6;++i)put(w,sp-24+4*i,first[i]);
    for(unsigned i=0;i<8;++i)put(w,sp-56+4*i,second[i]);
    c->r[0]=psr;c->r[1]=psr|128;c->r[2]=0;c->r[3]=0;c->r[4]=2;c->r[5]=0x24681000;
    c->r[6]=c->r[7]=0;c->r[8]=2;c->r[9]=h->r[9];c->r[12]=0x3000;
    c->r[13]=sp-56;c->r[14]=0x4104;c->r[15]=0x500c;c->cpsr=psr|128;c->flags_known=IVN_FLAGS;
    c->known|=0xf1ff; /* R9/R10/R11 remain exactly as supplied. */
    c->steps+=23;c->memory_ops+=16;c->depth+=3;
    c->frames[3]=(IvnFrame){0,0x1010,31,sp};c->frames[4]=(IvnFrame){0,0x3018,31,sp-24};
    c->frames[5]=(IvnFrame){0,0x4104,31,sp-56};w->now+=23;w->turns+=23;
    /* Closed-form counted-scheduler state for a held peer, no idle completion. */
    unsigned q=w->quantum[0],initial=a->world.next_cpu?0:a->world.remaining;
    unsigned left=23;if(initial && left>=initial)left-=initial;
    unsigned remaining=(initial && 23<initial)?initial-23:(q-left%q)%q;
    w->next_cpu=remaining?0:1;w->remaining=remaining;
    /* Global stop normalizes a selected blocked peer without another tick. */
    if(w->next_cpu==1){w->next_cpu=0;w->remaining=0;}
    const unsigned index[4]={3,6,12,19};const uint32_t pc[4]={0x100c,0x2008,0x3014,0x4100};
    const uint32_t dest[4]={0x2000,0x3000,0x4000,0x5000},ret[4]={0x1010,0,0x3018,0x4104};
    for(unsigned i=0;i<4;++i)out->events[out->journal.count++]=(IvnEvent){i==1?IVN_TAIL:IVN_CALL,0,pc[i],dest[i],ret[i],a->world.now+index[i]};
    w->events[0]=out->events[out->journal.count-1];return IVN_OK;
}
typedef struct Run {IvnStateCopy* actual;IvnArmBridge* bridge;const IvnWorld* origin;unsigned cursor;} Run;
static int events_equal(const IvnEvent* a,const IvnEvent* b,size_t n) {
    /* Full declared capacity, including unused witnesses; C padding is not state. */
    for(size_t i=0;i<n;++i)if(a[i].kind!=b[i].kind || a[i].cpu!=b[i].cpu || a[i].pc!=b[i].pc ||
        a[i].a!=b[i].a || a[i].b!=b[i].b || a[i].time!=b[i].time)return 0;
    return 1;
}
static IvnResult step(IvnWorld* w,unsigned cpu,void* arg) {
    Run* s=arg;if(cpu || s->cursor>=23 || w->cpu[0].r[15]!=status_route_records[s->cursor].pc)return IVN_UNSUPPORTED;
    uint64_t before=w->cpu[0].memory_ops;unsigned events=event_ops(s->cursor);
    IvnResult z=ivn_journal_reserve(&s->actual->journal,w,events);if(z!=IVN_OK)return z;
    z=ivn_arm_step(s->bridge,0);if(z!=IVN_OK)return z;
    if(w->cpu[0].r[15]!=status_route_next[s->cursor] || w->cpu[0].memory_ops!=before+data_ops[s->cursor] ||
       w->event_count!=events || !ivn_cpu_state_equal(w->cpu+1,s->origin->cpu+1) ||
       memcmp(&w->ipc,&s->origin->ipc,sizeof(w->ipc)) || memcmp(&w->exmem,&s->origin->exmem,sizeof(w->exmem)) ||
       memcmp(&w->port_pending,&s->origin->port_pending,sizeof(w->port_pending)))return IVN_INVALID;
    z=ivn_journal_drain(&s->actual->journal,w);if(z==IVN_OK)++s->cursor;return z;
}
IvnResult status_route_run(IvnStateCopy* a,IvnArmBridge* b,const IvnStateCopy* expected,uint32_t mask) {
    if(!expected)return IVN_INVALID;
    IvnResult z=status_route_preflight(a,b,mask);if(z!=IVN_OK)return z;
    z=ivn_state_separate(&a->world,&a->journal,&expected->world,&expected->journal);if(z!=IVN_OK)return z;
    IvnStateCopy origin={0};z=ivn_state_copy(&origin,&a->world,&a->journal);if(z!=IVN_OK)return z;
    Run run={a,b,&origin.world,0};const IvnNativeStep callbacks[2]={step,step};
    z=ivn_run_counted_to_stop(&a->world,callbacks,&run,0,STATUS_ROUTE_STOP);
    if(z==IVN_DONE) {
        if(run.cursor!=23)z=IVN_INVALID;
        else z=ivn_state_equal(&a->world,&a->journal,&expected->world,&expected->journal);
        if(z==IVN_OK && (!events_equal(a->events,expected->events,a->journal.capacity) ||
            !events_equal(a->world.events,expected->world.events,IVN_MAX_EVENTS)))z=IVN_INVALID;
        if(z==IVN_OK)z=IVN_DONE;
    }
    ivn_state_release(&origin);return z;
}
