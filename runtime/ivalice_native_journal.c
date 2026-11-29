#include "ivalice_native_journal.h"
#include <string.h>
static int overlaps(const void* a,size_t n,const void* b,size_t m) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    if(n>UINTPTR_MAX-x || m>UINTPTR_MAX-y)return 1;
    return x<y+m && y<x+n;
}
IvnResult ivn_journal_reserve(const IvnEventJournal* j,const IvnWorld* w,size_t additional) {
    if(!j || !j->events || !j->capacity || j->count>j->capacity)return IVN_INVALID;
    IvnResult z=ivn_validate(w);if(z!=IVN_OK)return z;
    if(!w->prepared)return IVN_INVALID;
    if(j->capacity>SIZE_MAX/sizeof(IvnEvent))return IVN_INVALID;
    size_t size=j->capacity*sizeof(IvnEvent);
    if(overlaps(j->events,size,w,sizeof(*w)) || overlaps(j->events,size,j,sizeof(*j)) ||
       overlaps(j,sizeof(*j),w,sizeof(*w)) ||
       overlaps(j,sizeof(*j),w->regions,w->region_count*sizeof(IvnRegion)) ||
       overlaps(j,sizeof(*j),w->maps,w->map_count*sizeof(IvnMap)) ||
       overlaps(j,sizeof(*j),w->targets,w->target_count*sizeof(IvnTarget)) ||
       overlaps(j->events,size,w->regions,w->region_count*sizeof(IvnRegion)) ||
       overlaps(j->events,size,w->maps,w->map_count*sizeof(IvnMap)) ||
       overlaps(j->events,size,w->targets,w->target_count*sizeof(IvnTarget)))return IVN_INVALID;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=&w->regions[i];
        if(overlaps(j->events,size,r->bytes,r->size) || overlaps(j->events,size,r->state,r->size) ||
           overlaps(j->events,size,r->permissions,r->size) || overlaps(j,sizeof(*j),r->bytes,r->size) ||
           overlaps(j,sizeof(*j),r->state,r->size) || overlaps(j,sizeof(*j),r->permissions,r->size))return IVN_INVALID;
    }
    size_t n=w->event_count;
    if(n>j->capacity-j->count || additional>j->capacity-j->count-n ||
       additional>w->event_limit-w->event_count)return IVN_LIMIT;
    uint64_t last=0;
    for(size_t i=0;i<j->count;++i) {
        const IvnEvent* e=&j->events[i];
        if(e->kind>IVN_IO_WRITE || e->cpu>1 || e->time<last || e->time>w->now)return IVN_INVALID;
        last=e->time;
    }
    for(size_t i=0;i<n;++i) {
        const IvnEvent* e=&w->events[i];
        if(e->kind>IVN_IO_WRITE || e->cpu>1 || e->time<last || e->time>w->now)return IVN_INVALID;
        last=e->time;
    }
    return IVN_OK;
}
IvnResult ivn_journal_drain(IvnEventJournal* j,IvnWorld* w) {
    IvnResult z=ivn_journal_reserve(j,w,0);if(z!=IVN_OK)return z;
    size_t n=w->event_count;
    /* Preflight complete: no discarded events and no guest state mutations. */
    if(n)memcpy(j->events+j->count,w->events,n*sizeof(IvnEvent));
    j->count+=n;w->event_count=0;return IVN_OK;
}
