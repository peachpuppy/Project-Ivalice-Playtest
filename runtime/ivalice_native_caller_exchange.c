#include "ivalice_native_caller_exchange.h"
#include "ivalice_native_checked_bus.h"
#include <stdlib.h>
#include <string.h>

static int event_equal(const IvnEvent* a,const IvnEvent* b,size_t n) {
    for(size_t i=0;i<n;++i)if(a[i].kind!=b[i].kind || a[i].cpu!=b[i].cpu || a[i].pc!=b[i].pc ||
        a[i].a!=b[i].a || a[i].b!=b[i].b || a[i].time!=b[i].time)return 0;
    return 1;
}
static IvnResult full_copy(IvnStateCopy* out,const IvnStateCopy* in) {
    if(in->journal.capacity!=in->journal_capacity)return IVN_INVALID;
    IvnResult z=ivn_state_copy(out,&in->world,&in->journal);
    if(z==IVN_OK)memcpy(out->events,in->events,in->journal_capacity*sizeof(IvnEvent));
    return z;
}
static IvnResult full_equal(const IvnStateCopy* a,const IvnStateCopy* b) {
    IvnResult z=ivn_state_equal(&a->world,&a->journal,&b->world,&b->journal);
    if(z==IVN_OK && (a->journal_capacity!=b->journal_capacity ||
       !event_equal(a->events,b->events,a->journal_capacity) ||
       !event_equal(a->world.events,b->world.events,IVN_MAX_EVENTS)))return IVN_INVALID;
    return z;
}
static int target_equal(const IvnTarget* a,const IvnTarget* b) {
    return a->cpu==b->cpu && a->pc==b->pc && a->thumb==b->thumb && a->mode==b->mode;
}
static IvnResult locate(const IvnWorld* w,uint32_t address,IvnRegion** out,uint32_t* offset,uint32_t* physical) {
    const IvnMap* map=NULL;IvnRegion* region=NULL;
    if((uint64_t)address+4>UINT64_C(0x100000000))return IVN_MEMORY;
    for(size_t i=0;i<w->map_count;++i)if(!w->maps[i].cpu && address>=w->maps[i].guest &&
        (uint64_t)address+4<=(uint64_t)w->maps[i].guest+w->maps[i].size) {
        if(map)return IVN_MEMORY;map=w->maps+i;
    }
    if(!map || !(map->permissions&IVN_R))return IVN_MEMORY;
    uint64_t p=(uint64_t)map->physical+address-map->guest;
    for(size_t i=0;i<w->region_count;++i)if(p>=w->regions[i].physical &&
        p+4<=(uint64_t)w->regions[i].physical+w->regions[i].size) {
        if(region)return IVN_MEMORY;region=w->regions+i;
    }
    if(!region)return IVN_MEMORY;
    *out=region;*offset=(uint32_t)(p-region->physical);if(physical)*physical=(uint32_t)p;
    return IVN_OK;
}
IvnResult ivn_caller_exchange_expected(const IvnStateCopy* h,IvnStateCopy* e,
    const IvnCallerExchangePackage* package,const Ixg6InputWitnessProposal* input) {
    if(!h || !e || !package || !package->profile || !input)return IVN_INVALID;
    IvnResult z=ivn_state_guards(h);if(z!=IVN_OK)return z;
    z=ivn_state_guards(e);if(z!=IVN_OK)return z;
    z=ivn_state_separate(&h->world,&h->journal,&e->world,&e->journal);if(z!=IVN_OK)return z;
    z=full_equal(h,e);if(z!=IVN_OK)return z;
    const IvaliceNativeCpuContext* c=h->world.cpu;
    const Ixg6ProfileProposal* p=package->profile;uint32_t stop=p->pc[3]+4;
    if(input->address!=c->r[8] || input->replacement!=c->r[9] || input->saved_irq!=c->r[0] ||
       c->depth!=5 || c->frame_limit<6 || !h->world.quantum[0] || h->world.event_count ||
       h->journal.count>h->journal.capacity || h->journal.capacity-h->journal.count<2 ||
       UINT64_MAX-c->steps<6 || UINT64_MAX-c->memory_ops<2 || UINT64_MAX-h->world.now<6 ||
       UINT64_MAX-h->world.turns<6)return IVN_INVALID;
    IvnRegion* r=NULL;uint32_t offset=0,physical=0;
    z=locate(&e->world,input->address,&r,&offset,&physical);if(z!=IVN_OK)return z;
    if(physical!=input->physical_address)return IVN_MEMORY;
    for(unsigned i=0;i<4;++i)if(r->permissions[offset+i]!=(IVN_R|IVN_W) ||
        r->state[offset+i]!=IVN_KNOWN)return IVN_MEMORY;
    /* All rejection checks precede writes to the reserved endpoint. W comes
     * only from the validated input witness, never from an expected-state seed. */
    IvaliceNativeCpuContext* out=e->world.cpu;
    out->r[5]=input->saved_irq;out->r[0]=input->old_word;out->r[1]=input->address;
    out->r[14]=stop;out->r[15]=stop;out->known|=0xc023u;
    out->frames[c->depth]=(IvnFrame){0,stop,31,c->r[13]};
    out->steps+=6;out->memory_ops+=2;e->world.now+=6;e->world.turns+=6;
    unsigned q=h->world.quantum[0],remaining=h->world.next_cpu?0:h->world.remaining;
    e->world.next_cpu=0;e->world.remaining=remaining>6?remaining-6:(q-(6-remaining)%q)%q;
    for(unsigned i=0;i<4;++i)r->bytes[offset+i]=(uint8_t)(input->replacement>>(8*i));
    e->events[e->journal.count++]=(IvnEvent){IVN_CALL,0,p->pc[3],p->pc[4],stop,h->world.now+3};
    e->events[e->journal.count++]=(IvnEvent){IVN_RETURNED,0,p->pc[5],stop,c->depth+1,h->world.now+5};
    e->world.events[0]=e->events[e->journal.count-1];return IVN_OK;
}

typedef struct Run {
    IvnStateCopy origin,expected;
    IvnContinuationStep path[6];IvnContinuationSpan span;
    IvnContinuationPlan plan;
    Ixg6ProtectedExtentProposal* extents;size_t count,capacity;
    IvnStateCopy* actual;IvnArmBridge* bridge;
    const IvnCallerExchangePackage* package;unsigned cursor;
} Run;
static int extent(Run* r,const void* base,size_t size,enum Ixg6StorageRoleProposal role) {
    if(!size)return 1;
    if(!base || r->count>=r->capacity)return 0;
    r->extents[r->count++]=(Ixg6ProtectedExtentProposal){base,size,role};return 1;
}
static int protect_copy(Run* run,const IvnStateCopy* s,enum Ixg6StorageRoleProposal role) {
    if(!extent(run,s,sizeof(*s),role) || !extent(run,s->regions,s->count*sizeof(IvnRegion),role) ||
       !extent(run,s->maps,s->map_count*sizeof(IvnMap),role) ||
       !extent(run,s->targets,s->target_count*sizeof(IvnTarget),role) ||
       !extent(run,s->events,s->journal_capacity*sizeof(IvnEvent),role) ||
       !extent(run,s->allocations,s->count*3*sizeof(uint8_t*),role) ||
       !extent(run,s->sizes,s->count*sizeof(uint32_t),role))return 0;
    for(size_t i=0;i<s->count;++i)for(unsigned k=0;k<3;++k)
        if(!extent(run,s->allocations[i*3+k],(size_t)s->sizes[i]+32,role))return 0;
    return 1;
}
static void release(Run* r) {
    free(r->extents);ivn_state_release(&r->expected);ivn_state_release(&r->origin);
}
static IvnResult reserve_capture(Run* run,IvnStateCopy* a,IvnArmBridge* b,
    const IvnCallerExchangePackage* package,Ixg6InputWitnessProposal* witness) {
    if(!ivn_checked_bus_inert())return IVN_UNSUPPORTED;
    IvnResult z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    if(a->journal.capacity!=a->journal_capacity)return IVN_INVALID;
    run->actual=a;run->bridge=b;run->package=package;
    z=full_copy(&run->origin,a);if(z!=IVN_OK)return z;
    z=full_copy(&run->expected,a);if(z!=IVN_OK)return z;
    /* The guard proves storage properties. The enclosing builder also binds
     * CONTENTS to the complete raw actual H before the one semantic W load. */
    z=full_equal(a,&run->expected);if(z!=IVN_OK)return z;
    const Ixg6ProfileProposal* p=package->profile;
    for(unsigned i=0;i<6;++i)run->path[i]=(IvnContinuationStep){
        p->pc[i],package->bank[0].sites[i].word,i==4?2u:0u,(i==3 || i==5)?1u:0u};
    run->span=(IvnContinuationSpan){a->world.cpu[0].r[8],4,IVN_R|IVN_W,1};
    run->plan=(IvnContinuationPlan){1,p->pc[0],p->pc[3]+4,p->stop_word,
        run->path,6,&run->span,1,64,32,64,64,8,&run->expected.world,&run->expected.journal};
    if(a->count>(SIZE_MAX-32)/6)return IVN_INVALID;
    run->capacity=32+a->count*6;
    run->extents=calloc(run->capacity,sizeof(*run->extents));if(!run->extents)return IVN_LIMIT;
    if(!extent(run,run,sizeof(*run),IXG6_OTHER_BOUND_STORAGE) ||
       !extent(run,&run->plan,sizeof(run->plan),IXG6_PLAN_STORAGE) ||
       !extent(run,run->path,sizeof(run->path),IXG6_PLAN_STORAGE) ||
       !extent(run,&run->span,sizeof(run->span),IXG6_PLAN_STORAGE) ||
       !extent(run,run->extents,run->capacity*sizeof(*run->extents),IXG6_OTHER_BOUND_STORAGE) ||
       !extent(run,package,sizeof(*package),IXG6_OTHER_BOUND_STORAGE) ||
       !protect_copy(run,&run->origin,IXG6_WITNESS_STORAGE) ||
       !protect_copy(run,&run->expected,IXG6_EXPECTED_RESERVED_STORAGE))return IVN_INVALID;
    Ixg6ProtectionProposal protection={&run->plan,run->extents,run->count};
    z=ixg6_preflight_capture_proposed(a,b,p,&package->origin,&protection,witness);
    if(z==IVN_OK && !ivn_checked_bus_inert())z=IVN_UNSUPPORTED;
    if(z==IVN_OK)z=full_equal(a,&run->origin);
    return z;
}
static IvnResult step(IvnWorld* world,unsigned cpu,void* opaque) {
    Run* r=opaque;const Ixg6ProfileProposal* p=r->package->profile;unsigned i=r->cursor;
    if(cpu || i>=6 || world!=&r->actual->world || world->cpu[0].r[15]!=p->pc[i])return IVN_UNSUPPORTED;
    if(!ivn_checked_bus_inert())return IVN_UNSUPPORTED;
    IvnResult z=ivn_journal_reserve(&r->actual->journal,world,r->path[i].events);if(z!=IVN_OK)return z;
    uint64_t before=world->cpu[0].memory_ops;
    z=ivn_arm_step(r->bridge,0);if(z!=IVN_OK)return z;
    if(!ivn_checked_bus_inert())return IVN_UNSUPPORTED;
    uint32_t next=i==5?p->pc[3]+4:p->pc[i+1];
    if(world->cpu[0].r[15]!=next || world->cpu[0].memory_ops!=before+r->path[i].data_ops ||
       world->event_count!=r->path[i].events || !ivn_cpu_state_equal(world->cpu+1,r->origin.world.cpu+1))return IVN_INVALID;
    z=ivn_journal_drain(&r->actual->journal,world);if(z==IVN_OK)++r->cursor;return z;
}
IvnResult ivn_caller_exchange_run(IvnStateCopy* a,IvnArmBridge* b,const IvnCallerExchangePackage* package) {
    if(!a || !b || !package || !package->profile || b->world!=&a->world ||
       package->bank[0].site_count!=7 || !package->bank[0].sites)return IVN_INVALID;
    Run run={0};Ixg6InputWitnessProposal witness;
    IvnResult z=reserve_capture(&run,a,b,package,&witness);
    if(z==IVN_OK)z=ivn_caller_exchange_expected(&run.origin,&run.expected,package,&witness);
    /* Allocation and plan bindings stay fixed after capture. Expected endpoints
     * remain independent, checked and protected throughout the six callbacks. */
    if(z==IVN_OK)z=ivn_state_guards(&run.expected);
    if(z==IVN_OK)z=ivn_state_separate(&a->world,&a->journal,&run.expected.world,&run.expected.journal);
    if(z==IVN_OK)z=full_equal(a,&run.origin);
    uint64_t counts[2]={b->compiled_instructions[0],b->compiled_instructions[1]},peer_cycles=b->cycles[1];
    uint32_t hash[2]={b->path_hash[0],b->path_hash[1]};
    const IvnNativeStep callbacks[2]={step,step};
    if(z==IVN_OK)z=ivn_run_counted_to_stop(&a->world,callbacks,&run,0,package->profile->pc[3]+4);
    if(z==IVN_DONE) {
        for(unsigned i=0;i<6;++i)hash[0]=(hash[0]^package->profile->pc[i])*16777619u;
        z=full_equal(a,&run.expected);
        if(z==IVN_OK && (run.cursor!=6 || b->world!=&a->world || b->compiled_instructions[0]!=counts[0]+6 ||
           b->compiled_instructions[1]!=counts[1] || b->path_hash[0]!=hash[0] || b->path_hash[1]!=hash[1] ||
           b->cycles[1]!=peer_cycles || !ivn_checked_bus_inert()))z=IVN_INVALID;
        if(z==IVN_OK)z=ivn_state_guards(a);
        if(z==IVN_OK)z=ivn_state_guards(&run.origin);
        if(z==IVN_OK)z=ivn_state_guards(&run.expected);
        if(z==IVN_OK)z=IVN_DONE;
    }
    release(&run);return z;
}
static IvnResult extend_targets(IvnStateCopy* a,const IvnCallerExchangePackage* p) {
    size_t capacity=p->origin.count+9;
    if(capacity<p->origin.count || capacity>65536 || capacity>SIZE_MAX/sizeof(IvnTarget))return IVN_INVALID;
    IvnTarget* t=malloc(capacity*sizeof(*t));if(!t)return IVN_LIMIT;
    size_t count=p->origin.count;memcpy(t,p->origin.targets,count*sizeof(*t));
    for(unsigned i=0;i<9;++i) {
        IvnTarget next={0,i<6?p->profile->pc[i]:p->profile->pc[3]+4,0,31};
        if(i>=7)next=(IvnTarget){1,p->profile->peer_pc+2*(i-7),1,31};
        unsigned found=0;for(size_t j=0;j<count;++j)found+=(unsigned)target_equal(t+j,&next);
        if(found>1){free(t);return IVN_INVALID;}if(!found)t[count++]=next;
    }
    /* Track the exact allocation extent, including deduplication slack. */
    IvnTarget* exact=malloc(count*sizeof(*exact));if(!exact){free(t);return IVN_LIMIT;}
    memcpy(exact,t,count*sizeof(*exact));free(t);
    free(a->targets);a->targets=exact;a->world.targets=exact;a->target_count=a->world.target_count=count;return IVN_OK;
}
static IvnResult seal(IvnWorld* w,const IvnCallerExchangePackage* p,unsigned write) {
    IvnRegion* regions[7];uint32_t offsets[7];
    for(unsigned i=0;i<7;++i) {
        uint32_t pc=i<6?p->profile->pc[i]:p->profile->pc[3]+4;
        IvnResult z=locate(w,pc,regions+i,offsets+i,NULL);if(z!=IVN_OK)return z;
        uint32_t word=0;
        for(unsigned j=0;j<4;++j) {
            unsigned k=offsets[i]+j;IvnRegion* r=regions[i];
            if(r->state[k]!=IVN_KNOWN || r->permissions[k]&~7u || !(r->permissions[k]&IVN_R))return IVN_MEMORY;
            word|=(uint32_t)r->bytes[k]<<(8*j);
        }
        if(word!=(i<6?p->bank[0].sites[i].word:p->profile->stop_word))return IVN_MEMORY;
    }
    if(write)for(unsigned i=0;i<7;++i)memset(regions[i]->permissions+offsets[i],IVN_R|IVN_X,4);
    return IVN_OK;
}
IvnResult ivn_caller_exchange_admit(IvnStateCopy* a,IvnArmBridge* b,const IvnCallerExchangePackage* p) {
    if(!a || !b || !p || !p->profile || b->world!=&a->world ||
       p->bank[0].site_count!=7 || !p->bank[0].sites || p->origin.count>65527 ||
       !p->origin.targets || p->origin.count!=a->world.target_count || !ivn_checked_bus_inert())return IVN_INVALID;
    IvnResult z=ivn_state_guards(a);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p,sizeof(*p),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(b,sizeof(*b),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->profile,sizeof(*p->profile),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->origin.targets,p->origin.count*sizeof(IvnTarget),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->bank[0].sites,7*sizeof(IvnArmSite),&a->world,&a->journal);if(z!=IVN_OK)return z;
    z=ivn_state_storage_separate(p->bank[0].edges,6*sizeof(IvnArmEdge),&a->world,&a->journal);if(z!=IVN_OK)return z;
    for(size_t i=0;i<p->origin.count;++i)if(!target_equal(a->targets+i,p->origin.targets+i))return IVN_INVALID;
    IvnStateCopy delta={0};z=full_copy(&delta,a);if(z!=IVN_OK)return z;
    z=extend_targets(&delta,p);if(z==IVN_OK)z=seal(&delta.world,p,1);
    IvnArmBridge checked=*b;checked.world=&delta.world;checked.bank[0]=p->bank[0];checked.bank[1]=p->bank[1];
    Run dry={0};Ixg6InputWitnessProposal witness;
    if(z==IVN_OK)z=reserve_capture(&dry,&delta,&checked,p,&witness);
    if(z==IVN_OK)z=seal(&a->world,p,0);
    if(z==IVN_OK) {
        /* All allocations and failure-prone checks precede this commit. */
        free(a->targets);a->targets=delta.targets;a->target_count=delta.target_count;
        a->world.targets=a->targets;a->world.target_count=a->target_count;
        delta.targets=NULL; /* Ownership transferred; release will not free it. */
        z=seal(&a->world,p,1);
        if(z==IVN_OK){b->bank[0]=p->bank[0];b->bank[1]=p->bank[1];}
    }
    release(&dry);ivn_state_release(&delta);return z;
}
