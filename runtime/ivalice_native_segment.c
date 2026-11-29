#include "ivalice_native_segment.h"
typedef struct SegmentRun {
    const IvnNativeStep* steps;void* arg;const IvnNativeSegment* plan;unsigned reached;
} SegmentRun;
static IvnResult selected_step(IvnWorld* w,unsigned c,void* arg) {
    SegmentRun* s=arg;
    if(c==s->plan->stop_cpu && w->cpu[c].r[15]==s->plan->stop_pc) {
        s->reached=1;return IVN_DONE; /* No native entry or subsequent idle. */
    }
    IvnResult z=s->steps[c](w,c,s->arg);
    return z==IVN_DONE?IVN_INVALID:z; /* Guest callback cannot claim this stop. */
}
static IvnResult run_segment(IvnWorld* w,const IvnNativeStep steps[2],void* arg,const IvnNativeSegment* p,unsigned global_stop) {
    if(!w || !p || !steps || !steps[0] || !steps[1] || p->prefix_cpu>1 || p->stop_cpu>1 ||
       p->first>1 || !p->quantum || (p->stop_pc&1))return IVN_INVALID;
    IvnResult z=ivn_validate(w);if(z!=IVN_OK)return z;
    if(!w->prepared || w->port_pending.active || w->cpu[0].blocked || w->cpu[1].blocked ||
       w->cpu[0].halted || w->cpu[1].halted)return IVN_INVALID;
    if(w->cpu[p->stop_cpu].r[15]==p->stop_pc)return IVN_INVALID;
    for(uint32_t i=0;i<p->prefix_steps;++i) {
        unsigned c=p->prefix_cpu;
        if(w->cpu[c].blocked || w->cpu[c].halted || w->port_pending.active)return IVN_UNSUPPORTED;
        if(w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
        if(w->now>=w->time_limit || w->turns>=w->turn_limit || w->cpu[c].steps>=w->cpu[c].step_limit)return IVN_LIMIT;
        if(c==p->stop_cpu && w->cpu[c].r[15]==p->stop_pc)return IVN_UNSUPPORTED;
        uint64_t before=w->cpu[c].steps,peer=w->cpu[c^1].steps;
        z=steps[c](w,c,arg);if(z!=IVN_OK)return z==IVN_DONE?IVN_INVALID:z;
        if(w->cpu[c].steps!=before+1 || w->cpu[c^1].steps!=peer)return IVN_INVALID;
        z=ivn_validate(w);if(z!=IVN_OK)return z;
        if(w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
        ++w->turns;z=ivn_advance(w,w->now+1);if(z!=IVN_OK)return z;
    }
    w->next_cpu=p->first;w->remaining=0;w->quantum[0]=w->quantum[1]=p->quantum;
    SegmentRun s={steps,arg,p,0};const IvnNativeStep wrappers[2]={selected_step,selected_step};
    if(global_stop)return ivn_run_counted_to_stop(w,wrappers,&s,p->stop_cpu,p->stop_pc);
    z=ivn_run_counted(w,wrappers,&s);
    return z==IVN_DONE && !s.reached?IVN_INVALID:z;
}
IvnResult ivn_run_segment(IvnWorld* w,const IvnNativeStep steps[2],void* arg,const IvnNativeSegment* p) {
    return run_segment(w,steps,arg,p,0);
}
IvnResult ivn_run_segment_to_stop(IvnWorld* w,const IvnNativeStep steps[2],void* arg,const IvnNativeSegment* p) {
    return run_segment(w,steps,arg,p,1);
}
