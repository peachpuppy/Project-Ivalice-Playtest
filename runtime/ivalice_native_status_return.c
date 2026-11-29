#include "ivalice_native_status_return.h"
#include <stdlib.h>
#include <string.h>

static int target_equal(const IvnTarget* a,const IvnTarget* b) {
    return a->cpu==b->cpu && a->pc==b->pc && a->thumb==b->thumb && a->mode==b->mode;
}
static IvnResult full_copy(IvnStateCopy* out,const IvnStateCopy* in) {
    IvnResult z=ivn_state_copy(out,&in->world,&in->journal);
    if(z==IVN_OK)memcpy(out->events,in->events,in->journal.capacity*sizeof(IvnEvent));
    return z;
}
static int events_equal(const IvnEvent* a,const IvnEvent* b,size_t n) {
    for(size_t i=0;i<n;++i)if(a[i].kind!=b[i].kind || a[i].cpu!=b[i].cpu || a[i].pc!=b[i].pc ||
        a[i].a!=b[i].a || a[i].b!=b[i].b || a[i].time!=b[i].time)return 0;
    return 1;
}
static IvnResult full_equal(const IvnStateCopy* a,const IvnStateCopy* b) {
    IvnResult z=ivn_state_equal(&a->world,&a->journal,&b->world,&b->journal);
    if(z==IVN_OK && (!events_equal(a->events,b->events,a->journal.capacity) ||
        !events_equal(a->world.events,b->world.events,IVN_MAX_EVENTS)))return IVN_INVALID;
    return z;
}
/* Metadata resolution only; direct backing access never charges a data op. */
static IvnResult locate(const IvnWorld* w,uint32_t pc,uint32_t n,IvnRegion** region,uint32_t* offset) {
    const IvnMap* map=NULL;unsigned found=0;
    if((uint64_t)pc+n>UINT64_C(0x100000000))return IVN_MEMORY;
    for(size_t i=0;i<w->map_count;++i)if(!w->maps[i].cpu && pc>=w->maps[i].guest &&
        (uint64_t)pc+n<=(uint64_t)w->maps[i].guest+w->maps[i].size) {map=w->maps+i;++found;}
    if(found!=1 || !(map->permissions&IVN_R))return IVN_MEMORY;
    uint64_t physical=(uint64_t)map->physical+pc-map->guest;found=0;
    for(size_t i=0;i<w->region_count;++i)if(physical>=w->regions[i].physical &&
        physical+n<=(uint64_t)w->regions[i].physical+w->regions[i].size) {
        *region=w->regions+i;*offset=(uint32_t)(physical-w->regions[i].physical);++found;
    }
    return found==1?IVN_OK:IVN_MEMORY;
}
static IvnResult seal(IvnWorld* w,const StatusRouteProfile* p) {
    for(unsigned i=0;i<28;++i) {
        uint32_t pc=i<25?p->pc[i]:p->stop[i-25],word=0,off=0;
        IvnRegion* r=NULL;IvnResult z=locate(w,pc,4,&r,&off);if(z!=IVN_OK)return z;
        for(unsigned j=0;j<4;++j) {
            if(r->state[off+j]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
            if(r->permissions[off+j]&~7u || !(r->permissions[off+j]&IVN_R))return IVN_MEMORY;
            word|=(uint32_t)r->bytes[off+j]<<(8*j);
        }
        /* Executed words are checked by the closed descriptor after sealing;
         * return-site bytes are separately bound, never decoded/dispatched. */
        if(i>=25 && word!=p->stop_word[i-25])return IVN_MEMORY;
        memset(r->permissions+off,IVN_R|IVN_X,4);
    }
    return IVN_OK;
}
static IvnResult union_targets(IvnStateCopy* a,const IvnStatusReturnPackage* p) {
    size_t capacity=p->origin.count+30;
    if(capacity<p->origin.count || capacity>SIZE_MAX/sizeof(IvnTarget))return IVN_INVALID;
    IvnTarget* t=malloc(capacity*sizeof(*t));if(!t)return IVN_INVALID;
    size_t count=p->origin.count;memcpy(t,p->origin.targets,count*sizeof(*t));
    for(unsigned i=0;i<30;++i) {
        IvnTarget next={i>=28?1u:0u,i<25?p->profile->pc[i]:i<28?p->profile->stop[i-25]:
            p->profile->peer_pc+2*(i-28),i>=28?1u:0u,31};
        unsigned found=0;for(size_t j=0;j<count;++j)if(target_equal(t+j,&next))++found;
        if(found>1){free(t);return IVN_INVALID;}if(!found)t[count++]=next;
    }
    free(a->targets);a->targets=t;a->target_count=a->world.target_count=count;a->world.targets=t;
    return IVN_OK;
}
IvnResult ivn_status_return_admit(IvnStateCopy* a,IvnArmBridge* b,const IvnStatusReturnPackage* p) {
    if(!a || !b || !p || !p->profile || b->world!=&a->world)return IVN_INVALID;
    IvnResult z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p,sizeof(*p),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(b,sizeof(*b),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->profile,sizeof(*p->profile),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=status_route_profile_validate(p->profile);if(z!=IVN_OK)return z;
    if(p->profile->variant!=SRD_RETURN25 || a->world.target_count!=p->origin.count ||
       a->journal.capacity!=512 || p->origin.count>65536 || (p->origin.count && !p->origin.targets))return IVN_INVALID;
    z=ivn_state_storage_separate(p->origin.targets,p->origin.count*sizeof(IvnTarget),&a->world,&a->journal);
    if(z!=IVN_OK)return z;
    if(p->bank[0].site_count!=28 || p->bank[0].edge_count!=25 ||
       p->bank[1].site_count || p->bank[1].edge_count)return IVN_INVALID;
    z=ivn_state_storage_separate(p->bank[0].sites,28*sizeof(IvnArmSite),&a->world,&a->journal);
    if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->bank[0].edges,25*sizeof(IvnArmEdge),&a->world,&a->journal);
    if(z!=IVN_OK)return z;
    for(size_t i=0;i<p->origin.count;++i)if(!target_equal(a->world.targets+i,p->origin.targets+i))return IVN_INVALID;
    IvnStateCopy delta={0};z=full_copy(&delta,a);if(z!=IVN_OK)return z;
    z=union_targets(&delta,p);if(z==IVN_OK)z=seal(&delta.world,p->profile);
    IvnArmBridge checked=*b;checked.world=&delta.world;checked.bank[0]=p->bank[0];checked.bank[1]=p->bank[1];
    if(z==IVN_OK)z=status_route_descriptor_preflight(&delta,&checked,p->profile,&p->origin,255);
    if(z==IVN_OK)z=union_targets(a,p); /* Allocate before writing actual permissions. */
    if(z==IVN_OK)z=seal(&a->world,p->profile);
    if(z==IVN_OK)z=full_equal(a,&delta);
    if(z==IVN_OK){b->bank[0]=p->bank[0];b->bank[1]=p->bank[1];}
    ivn_state_release(&delta);return z;
}
static IvnResult put(IvnWorld* w,uint32_t pc,uint32_t value) {
    IvnRegion* r=NULL;uint32_t off=0;IvnResult z=locate(w,pc,4,&r,&off);if(z!=IVN_OK)return z;
    for(unsigned j=0;j<4;++j) {
        if(r->permissions[off+j]!=(IVN_R|IVN_W))return IVN_MEMORY;
        r->bytes[off+j]=(uint8_t)(value>>(8*j));r->state[off+j]=IVN_KNOWN;
    }
    return IVN_OK;
}
IvnResult ivn_status_return_expected(const IvnStateCopy* a,IvnStateCopy* out,const IvnStatusReturnPackage* package) {
    if(!a || !out || !package || !package->profile)return IVN_INVALID;
    const StatusRouteProfile* p=package->profile;
    IvnResult z=status_route_profile_validate(p);if(z!=IVN_OK || p->variant!=SRD_RETURN25)return IVN_INVALID;
    z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    z=ivn_journal_reserve(&a->journal,&a->world,5);if(z!=IVN_OK)return z;
    if(a->world.cpu[0].depth!=3 || a->world.cpu[0].frame_limit<6 || a->world.cpu[0].r[13]<56 ||
       !a->world.quantum[0] || a->world.event_count)return IVN_INVALID;
    z=full_copy(out,a);if(z!=IVN_OK)return z;
    const IvaliceNativeCpuContext* h=a->world.cpu;IvaliceNativeCpuContext* c=out->world.cpu;
    uint32_t sp=h->r[13],args[4]={p->caller_value,p->literal_value[0],0,0};
    uint32_t body[16];memcpy(body,h->r,sizeof(body));body[3]=0;body[14]=p->stop[0];
    unsigned index=0;
    for(unsigned r=0;r<16;++r)if(p->outer_save&(1u<<r)) {
        z=put(&out->world,sp-24+4*index++,body[r]);if(z!=IVN_OK)return z;
    }
    for(unsigned i=0;i<4;++i)body[p->body_destination[i]]=args[p->body_source[i]];
    body[14]=p->stop[1];index=0;
    for(unsigned r=0;r<16;++r)if(p->nested_save&(1u<<r)) {
        z=put(&out->world,sp-56+4*index++,body[r]);if(z!=IVN_OK)return z;
    }
    for(unsigned i=0;i<4;++i) {
        c->r[p->body_destination[i]]=args[p->body_source[i]];
        c->known|=1u<<p->body_destination[i];
    }
    for(unsigned i=0;i<4;++i) {
        c->r[p->nested_destination[i]]=args[p->nested_source[i]];
        c->known|=1u<<p->nested_destination[i];
    }
    uint32_t status=(h->cpsr&~(IVN_N|IVN_Z))|IVN_Z;
    c->r[0]=status&128;c->r[1]=status|128;c->r[2]=c->r[3]=0;c->r[12]=p->pc[7];
    c->r[13]=sp-56;c->r[14]=p->stop[2];c->r[15]=p->stop[2];c->known|=0xf00f;
    c->cpsr=status|128;c->flags_known=IVN_FLAGS;c->steps+=25;c->memory_ops+=16;c->depth+=2;
    c->frames[3]=(IvnFrame){0,p->stop[0],31,sp};c->frames[4]=(IvnFrame){0,p->stop[1],31,sp-24};
    c->frames[5]=(IvnFrame){0,p->stop[2],31,sp-56};out->world.now+=25;out->world.turns+=25;
    unsigned q=a->world.quantum[0],initial=a->world.next_cpu?0:a->world.remaining,left=25;
    if(initial && left>=initial)left-=initial;
    unsigned remaining=(initial && 25<initial)?initial-25:(q-left%q)%q;
    out->world.next_cpu=0;out->world.remaining=remaining;
    const unsigned offset[5]={3,6,12,19,24};
    const uint32_t from[5]={p->pc[3],p->pc[6],p->pc[12],p->pc[19],p->pc[24]};
    const uint32_t to[5]={p->pc[4],p->pc[7],p->pc[13],p->pc[20],p->stop[2]};
    const uint32_t b[5]={p->stop[0],0,p->stop[1],p->stop[2],h->depth+3};
    for(unsigned i=0;i<5;++i)out->events[out->journal.count++]=(IvnEvent){
        i==1?IVN_TAIL:i==4?IVN_RETURNED:IVN_CALL,0,from[i],to[i],b[i],a->world.now+offset[i]};
    out->world.events[0]=out->events[out->journal.count-1];return IVN_OK;
}
typedef struct Run {IvnStateCopy* actual;IvnArmBridge* bridge;const IvnStateCopy* origin;const StatusRouteProfile* p;unsigned cursor;} Run;
static IvnResult step(IvnWorld* w,unsigned cpu,void* arg) {
    Run* s=arg;unsigned i=s->cursor;if(cpu || i>=25 || w->cpu[0].r[15]!=s->p->pc[i])return IVN_UNSUPPORTED;
    unsigned events=i==3 || i==6 || i==12 || i==19 || i==24;
    unsigned data=i==0 || i==4?1:i==7?6:i==13?8:0;
    uint32_t next=i==24?s->p->stop[2]:s->p->pc[i+1];uint64_t before=w->cpu[0].memory_ops;
    IvnResult z=ivn_journal_reserve(&s->actual->journal,w,events);if(z!=IVN_OK)return z;
    z=ivn_arm_step(s->bridge,0);if(z!=IVN_OK)return z;
    if(w->cpu[0].r[15]!=next || w->cpu[0].memory_ops!=before+data || w->event_count!=events ||
       !ivn_cpu_state_equal(w->cpu+1,s->origin->world.cpu+1) ||
       memcmp(&w->ipc,&s->origin->world.ipc,sizeof(w->ipc)) || memcmp(&w->exmem,&s->origin->world.exmem,sizeof(w->exmem)) ||
       memcmp(&w->port_pending,&s->origin->world.port_pending,sizeof(w->port_pending)))return IVN_INVALID;
    z=ivn_journal_drain(&s->actual->journal,w);if(z==IVN_OK)++s->cursor;return z;
}
IvnResult ivn_status_return_run(IvnStateCopy* a,IvnArmBridge* b,const IvnStatusReturnPackage* p) {
    if(!a || !b || !p || !p->profile)return IVN_INVALID;
    IvnResult z=status_route_descriptor_preflight(a,b,p->profile,&p->origin,255);if(z!=IVN_OK)return z;
    IvnStateCopy origin={0},expected={0};z=full_copy(&origin,a);if(z!=IVN_OK)return z;
    z=ivn_status_return_expected(&origin,&expected,p);
    uint64_t counts[2]={b->compiled_instructions[0],b->compiled_instructions[1]};
    uint32_t hash[2]={b->path_hash[0],b->path_hash[1]};uint64_t peer_cycles=b->cycles[1];
    Run run={a,b,&origin,p->profile,0};const IvnNativeStep callbacks[2]={step,step};
    if(z==IVN_OK)z=ivn_run_counted_to_stop(&a->world,callbacks,&run,0,p->profile->stop[2]);
    if(z==IVN_DONE) {
        for(unsigned i=0;i<25;++i)hash[0]=(hash[0]^p->profile->pc[i])*16777619u;
        z=full_equal(a,&expected);
        if(z==IVN_OK && (run.cursor!=25 || b->world!=&a->world || b->compiled_instructions[0]!=counts[0]+25 ||
           b->compiled_instructions[1]!=counts[1] || b->path_hash[0]!=hash[0] || b->path_hash[1]!=hash[1] ||
           b->cycles[1]!=peer_cycles))z=IVN_INVALID;
        if(z==IVN_OK)z=IVN_DONE;
    }
    ivn_state_release(&expected);ivn_state_release(&origin);return z;
}
