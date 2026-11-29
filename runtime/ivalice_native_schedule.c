/* Shared checked memory, delay completion and validation remain in the context.
 * This adapter avoids charging a compiled step twice through ivn_run's older
 * uncounted callback interface. Timing remains explicit logical bookkeeping. */
#include "ivalice_native_schedule.h"
#include <string.h>
static IvnResult run_counted(IvnWorld* w,const IvnNativeStep steps[2],void* arg,int stop_cpu,uint32_t stop_pc) {
    IvnResult z=ivn_validate(w);if(z!=IVN_OK)return z;
    if(!w->prepared || !steps || !steps[0] || !steps[1])return IVN_INVALID;
    for(;;) {
        if(stop_cpu>=0 && w->cpu[stop_cpu].r[15]==stop_pc) {
            const IvaliceNativeCpuContext* p=&w->cpu[stop_cpu];
            if(!(p->known&0x8000u))return IVN_UNKNOWN_VALUE;
            if(p->blocked || p->halted || (stop_pc&((p->cpsr&32u)?1u:3u)))return IVN_INVALID;
            if(w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
            for(unsigned i=0;i<2;++i)if(w->cpu[i].blocked && w->cpu[i].deadline &&
                w->cpu[i].deadline<=w->now)return IVN_UNSUPPORTED;
            /* Preserve the pending-return check normally performed by advance,
             * without advancing or completing anything at the reached stop. */
            if(w->port_pending.active) {
                const IvaliceNativeCpuContext* peer=&w->cpu[1];const IvnPortDelayPending* q=&w->port_pending;
                if(peer->r[15]!=w->port_delay.pc || peer->continuation!=w->port_delay.pc+2 ||
                   peer->depth!=q->depth || peer->r[13]!=q->sp || peer->r[14]!=q->lr ||
                   (peer->cpsr&255u)!=q->control || (peer->known&0xe000u)!=0xe000u ||
                   memcmp(peer->frames,q->frames,peer->depth*sizeof(IvnFrame)))return IVN_RETURN;
            }
            /* Retain the ordinary next-runnable bookkeeping, without idle,
             * dispatch, delay completion or a spare execution-budget check. */
            unsigned c=w->next_cpu;
            if(w->cpu[c].blocked || w->cpu[c].halted){w->next_cpu=c^1u;w->remaining=0;}
            return IVN_DONE;
        }
        z=ivn_advance(w,w->now);if(z!=IVN_OK)return z;
        if(w->cpu[0].halted && w->cpu[1].halted)return stop_cpu>=0?IVN_UNSUPPORTED:IVN_DONE;
        unsigned c=w->next_cpu;
        if(w->cpu[c].blocked || w->cpu[c].halted) {c^=1u;w->next_cpu=c;w->remaining=0;}
        if(w->cpu[c].blocked || w->cpu[c].halted) {
            uint64_t next=UINT64_MAX;
            for(unsigned i=0;i<2;++i)if(w->cpu[i].blocked && w->cpu[i].deadline && w->cpu[i].deadline<next)next=w->cpu[i].deadline;
            if(next==UINT64_MAX)return IVN_BLOCKED;
            z=ivn_advance(w,next);if(z!=IVN_OK)return z;continue;
        }
        if(w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
        if(w->turns>=w->turn_limit || w->now>=w->time_limit || w->cpu[c].steps>=w->cpu[c].step_limit)return IVN_LIMIT;
        uint64_t before=w->cpu[c].steps,peer=w->cpu[c^1u].steps;
        z=steps[c](w,c,arg);if(z!=IVN_OK)return stop_cpu>=0 && z==IVN_DONE?IVN_INVALID:z;
        if(w->cpu[c].steps!=before+1 || w->cpu[c^1u].steps!=peer)return IVN_INVALID;
        z=ivn_validate(w);if(z!=IVN_OK)return z;
        if(w->ipc.master_enable[0] || w->ipc.master_enable[1])return IVN_UNSUPPORTED;
        ++w->turns;z=ivn_advance(w,w->now+1);if(z!=IVN_OK)return z;
        if(!w->remaining)w->remaining=w->quantum[c];
        if(!--w->remaining)w->next_cpu=c^1u;
    }
}
IvnResult ivn_run_counted(IvnWorld* w,const IvnNativeStep steps[2],void* arg) {
    return run_counted(w,steps,arg,-1,0); /* Legacy ordering/acceptance unchanged. */
}
IvnResult ivn_run_counted_to_stop(IvnWorld* w,const IvnNativeStep steps[2],void* arg,unsigned cpu,uint32_t pc) {
    if(cpu>1 || (pc&1u))return IVN_INVALID;
    return run_counted(w,steps,arg,(int)cpu,pc);
}
