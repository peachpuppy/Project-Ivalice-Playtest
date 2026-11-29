#include "ivalice_native_exmem_extension.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Extension {
    IvnArmBridge bridge;
    const IvnPostSyncCase* old;const IvnExmemObservation* observation;
    const IvnStateCopy* origin;IvnStateCopy* before;IvnStateCopy* after;
    unsigned cursor,producer,consumer,request,checkpoint,original_log;
} Extension;
static IvnResult expect_cpu(IvnWorld* w,unsigned c,const IvnDelayCpu* e,const IvnWorld* origin) {
    IvaliceNativeCpuContext* p=&w->cpu[c];
    if(p->known!=e->known || p->flags_known!=e->flags_known || ((p->cpsr^e->cpsr)&(255u|e->flags_known)) ||
       p->depth!=e->depth || memcmp(p->frames,e->frames,p->depth*sizeof(IvnFrame)) ||
       p->steps!=origin->cpu[c].steps+e->steps || p->memory_ops!=origin->cpu[c].memory_ops+e->memory_ops ||
       memcmp(p->banks,origin->cpu[c].banks,sizeof(p->banks)))return IVN_INVALID;
    for(unsigned r=0;r<16;++r)if((e->known&(1u<<r)) && p->r[r]!=e->r[r])return IVN_INVALID;
    return IVN_OK;
}
static void set_cpu(IvaliceNativeCpuContext* p,const IvnDelayCpu* e,const IvaliceNativeCpuContext* origin) {
    p->known=e->known;p->flags_known=e->flags_known;p->cpsr=(p->cpsr&~(255u|e->flags_known))|(e->cpsr&(255u|e->flags_known));
    for(unsigned r=0;r<16;++r)if(e->known&(1u<<r))p->r[r]=e->r[r];
    p->depth=e->depth;memcpy(p->frames,e->frames,e->depth*sizeof(IvnFrame));
    p->steps=origin->steps+e->steps;p->memory_ops=origin->memory_ops+e->memory_ops;
}
static IvnResult physical(const IvnWorld* w,unsigned c,uint32_t pc,uint32_t* result) {
    unsigned found=0;
    for(size_t i=0;i<w->map_count;++i) {
        const IvnMap* m=w->maps+i;
        if(m->cpu==c && pc>=m->guest && (uint64_t)pc<m->guest+(uint64_t)m->size) {*result=m->physical+pc-m->guest;++found;}
    }
    return found==1?IVN_OK:IVN_MEMORY;
}
static IvnResult memory_view(IvnWorld* w,const IvnDelayPatch* patches,unsigned count,const IvnDelayRetirement* seals,unsigned nseal) {
    for(unsigned j=0;j<count;++j) {
        const IvnDelayPatch* p=patches+j;uint64_t offset=0;unsigned found=0;
        if(!p->width || p->width>4 || p->state>IVN_SCRATCH)return IVN_INVALID;
        for(size_t i=0;i<w->region_count;++i) {
            IvnRegion* r=w->regions+i;
            if(p->offset>=offset && (uint64_t)p->offset+p->width<=offset+r->size) {
                ++found;for(unsigned k=0;k<p->width;++k) {
                    unsigned a=(unsigned)(p->offset-offset)+k;r->state[a]=(uint8_t)p->state;
                    if(p->state==IVN_KNOWN)r->bytes[a]=(uint8_t)(p->value>>(k*8));
                }
            }
            offset+=r->size;
        }
        if(found!=1)return IVN_MEMORY;
    }
    for(unsigned j=0;j<nseal;++j) {
        uint32_t a;IvnResult z=physical(w,seals[j].cpu,seals[j].pc,&a);if(z!=IVN_OK)return z;
        unsigned n=seals[j].cpu==1 && (seals[j].pc==w->port_delay.pc || seals[j].pc==w->port_delay.pc+2)?2:4,found=0;
        for(size_t i=0;i<w->region_count;++i) {
            IvnRegion* r=w->regions+i;
            if(a>=r->physical && (uint64_t)a+n<=r->physical+(uint64_t)r->size) {memset(r->permissions+a-r->physical,IVN_R|IVN_X,n);++found;}
        }
        if(found!=1)return IVN_MEMORY;
    }
    return IVN_OK;
}
/* Unknown raw bits and inactive frame slots at the accepted old checkpoint
 * are witnesses only. Their masks/known values/control/active frames remain
 * independently expected. They are never copied into an execution world. */
static void witness(IvnStateCopy* e,const IvnWorld* actual) {
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext* p=e->world.cpu+c;const IvaliceNativeCpuContext* a=actual->cpu+c;
        for(unsigned r=0;r<16;++r)if(!(p->known&(1u<<r)))p->r[r]=a->r[r];
        p->cpsr=(p->cpsr&(255u|p->flags_known))|(a->cpsr&~(255u|p->flags_known));
        for(unsigned i=p->depth;i<IVN_MAX_FRAMES;++i)p->frames[i]=a->frames[i];
    }
    for(size_t i=0;i<actual->region_count;++i)for(unsigned k=0;k<e->regions[i].size;++k)
        if(e->regions[i].state[k]!=IVN_KNOWN)e->regions[i].bytes[k]=actual->regions[i].bytes[k];
}
static IvnResult shared(const IvnWorld* w,const IvnPostSyncCase* old) {
    unsigned found=0;uint32_t value=0;
    if(!old->shared_width || old->shared_width>4)return IVN_INVALID;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=w->regions+i;
        if(old->shared_physical>=r->physical && (uint64_t)old->shared_physical+old->shared_width<=r->physical+(uint64_t)r->size) {
            ++found;unsigned a=old->shared_physical-r->physical;
            for(unsigned k=0;k<old->shared_width;++k) {
                if(r->state[a+k]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;value|=(uint32_t)r->bytes[a+k]<<(8*k);
            }
        }
    }
    return found==1 && value==old->shared_value?IVN_OK:IVN_INVALID;
}
static IvnResult extension_step(IvnWorld* w,unsigned c,void* arg) {
    Extension* x=arg;const IvnPostSyncCase* old=x->old;IvnResult z;
    if(x->cursor==45 && !x->producer) {
        if(w->now!=x->origin->world.now+45 || w->turns!=x->origin->world.turns+45)return IVN_INVALID;
        for(unsigned i=0;i<2;++i) {z=expect_cpu(w,i,&old->producer[i],&x->origin->world);if(z!=IVN_OK)return z;}
        IvnStateCopy e={0};z=ivn_state_copy(&e,&x->origin->world,&x->origin->journal);if(z!=IVN_OK)return z;
        z=memory_view(&e.world,old->producer_patches,old->producer_patch_count,old->producer_seals,old->producer_seal_count);
        if(z==IVN_OK)for(size_t i=0;i<w->region_count;++i) {
            IvnRegion* a=w->regions+i,*b=e.regions+i;
            if(memcmp(a->state,b->state,a->size) || memcmp(a->permissions,b->permissions,a->size)){z=IVN_INVALID;break;}
            for(unsigned k=0;k<a->size;++k)if(b->state[k]==IVN_KNOWN && a->bytes[k]!=b->bytes[k]){z=IVN_INVALID;break;}
        }
        ivn_state_release(&e);if(z!=IVN_OK)return z;z=shared(w,old);if(z!=IVN_OK)return z;++x->producer;
    }
    uint32_t expected_pc;
    if(x->cursor<141) {
        const IvnDelayRetirement* r=old->run.retired+x->cursor;
        if(r->cpu!=c)return IVN_INVALID;expected_pc=r->pc;
    } else {
        if(c || x->cursor>=149)return IVN_INVALID;expected_pc=x->observation->checkpoint_pc+4*(x->cursor-141);
        if(x->cursor==141) {
            if(x->checkpoint++)return IVN_INVALID;
            printf("%s_EXMEM_OLD_CHECKPOINT_PASS case=%u first=%u quantum=%u fixture=%u steps=141 history=%zu now=%llu deadline=%llu pending=1\n",
                x->original_log?"NATIVE":"AUTHORED",old->run.case_index,old->run.first,old->run.quantum,x->observation->fixture,
                x->before->journal.count,(unsigned long long)w->now,(unsigned long long)w->cpu[1].deadline);
        }
    }
    if(w->cpu[c].r[15]!=expected_pc)return IVN_INVALID;
    if(c==1 && expected_pc==w->port_delay.pc && x->request++)return IVN_UNSUPPORTED;
    unsigned consumer=c==1 && expected_pc==old->consumer_pc;
    if(consumer) {if(x->consumer)return IVN_INVALID;z=shared(w,old);if(z!=IVN_OK)return z;}
    IvaliceNativeCpuContext peer=w->cpu[c^1];z=ivn_arm_step(&x->bridge,c);if(z!=IVN_OK)return z;
    if(memcmp(&peer,w->cpu+(c^1),sizeof(peer)))return IVN_INVALID;
    if(consumer) {
        if(old->consumer_reg>=15 || !(w->cpu[1].known&(1u<<old->consumer_reg)) || w->cpu[1].r[old->consumer_reg]!=old->shared_value)return IVN_INVALID;
        ++x->consumer;
    }
    ++x->cursor;
    if(x->cursor==141){witness(x->before,w);witness(x->after,w);}
    return IVN_OK;
}
static IvnResult views(IvnStateCopy* before,IvnStateCopy* after,const IvnStateCopy* origin,const IvnPostSyncCase* old,const IvnExmemObservation* e) {
    IvnResult z=ivn_state_copy(before,&origin->world,&origin->journal);if(z!=IVN_OK)return z;
    IvnWorld* w=&before->world;
    for(unsigned c=0;c<2;++c) {
        set_cpu(w->cpu+c,&old->run.cpu[c],origin->world.cpu+c);w->cpu[c].halted=0;w->cpu[c].blocked=c==1;
        if(w->cpu[c].steps!=e->before_steps[c] || w->cpu[c].memory_ops!=e->before_memory[c])return IVN_INVALID;
    }
    w->now=e->before_time;w->turns=e->before_turns;w->next_cpu=e->before_next;w->remaining=e->before_remaining;
    w->quantum[0]=w->quantum[1]=e->quantum;w->ipc=old->run.ipc;
    w->cpu[1].deadline=old->deadline;w->cpu[1].continuation=w->port_delay.pc+2;w->cpu[1].delay_used+=old->max_ticks;
    w->port_pending.active=old->pending.active;w->port_pending.depth=old->pending.depth;
    w->port_pending.sp=old->pending.sp;w->port_pending.lr=old->pending.lr;w->port_pending.control=old->pending.control;
    memcpy(w->port_pending.frames,old->pending.frames,old->pending.depth*sizeof(IvnFrame));
    z=memory_view(w,old->run.patches,old->run.patch_count,old->seals,old->seal_count);if(z!=IVN_OK)return z;
    for(unsigned j=0;j<old->run.event_count;++j) {
        if(before->journal.count>=before->journal.capacity)return IVN_LIMIT;
        IvnEvent event=old->run.events[j];event.time+=origin->world.now;before->events[before->journal.count++]=event;
    }
    if(before->journal.count!=e->history_before || w->cpu[1].deadline!=e->deadline)return IVN_INVALID;
    z=ivn_state_copy(after,w,&before->journal);if(z!=IVN_OK)return z;w=&after->world;
    set_cpu(w->cpu,&e->cpu0_after,origin->world.cpu);w->now=e->after_time;w->turns=e->after_turns;
    w->next_cpu=e->after_next;w->remaining=e->after_remaining;
    for(unsigned c=0;c<2;++c)if(w->cpu[c].steps!=e->after_steps[c] || w->cpu[c].memory_ops!=e->after_memory[c])return IVN_INVALID;
    w->exmem=(IvaliceExmemState){1,{e->parameters.view[0]&0x7f,e->parameters.view[1]&0x7f},(e->parameters.view[0]&~0x7fu)|0x880,1};
    IvnDelayRetirement suffix[8];for(unsigned j=0;j<8;++j)suffix[j]=(IvnDelayRetirement){0,e->checkpoint_pc+4*j};
    z=memory_view(w,NULL,0,suffix,8);if(z!=IVN_OK)return z;
    if(after->journal.count+4>after->journal.capacity)return IVN_LIMIT;
    for(unsigned j=0;j<4;++j)after->events[after->journal.count++]=e->io[j];
    return after->journal.count==e->history_after?IVN_OK:IVN_INVALID;
}
static IvnResult extend(IvnWorld* w,IvnArmBridge* b,IvnEventJournal* journal,const IvnPostSyncCase* old,
                       const IvnExmemObservation* observations,size_t count,unsigned original_log,
                       IvnExmemContinuation continuation,void* continuation_arg) {
    if(!w || !b || b->world!=w || !old || !observations || count!=4 || original_log>1)return IVN_INVALID;
    if(!old->run.retired || old->run.retired_count!=141 || old->pending.depth>IVN_MAX_FRAMES ||
       old->run.event_count>IVN_MAX_EVENTS || (old->run.event_count && !old->run.events) ||
       old->run.patch_count>65536 || (old->run.patch_count && !old->run.patches) ||
       old->producer_patch_count>65536 || (old->producer_patch_count && !old->producer_patches) ||
       old->seal_count>65536 || (old->seal_count && !old->seals) ||
       old->producer_seal_count>65536 || (old->producer_seal_count && !old->producer_seals) ||
       !old->max_ticks || old->max_ticks>0x7fffffffu)return IVN_INVALID;
    for(unsigned c=0;c<2;++c)if(old->start[c].depth>IVN_MAX_FRAMES || old->producer[c].depth>IVN_MAX_FRAMES ||
        old->run.cpu[c].depth>IVN_MAX_FRAMES || old->start[c].steps || old->start[c].memory_ops)return IVN_INVALID;
    unsigned admitted=0;
    for(size_t k=0;k<count;++k) {
        const IvnExmemObservation* e=observations+k;
        if(e->fixture>3 || (admitted&(1u<<e->fixture)) || e->cpu0_after.depth>IVN_MAX_FRAMES ||
           e->case_index!=old->run.case_index || e->first!=old->run.first || e->quantum!=old->run.quantum ||
           e->checkpoint_pc!=old->stop_pc || e->checkpoint_pc>UINT32_MAX-32 || e->stop_pc!=e->checkpoint_pc+32 ||
           e->before_time!=old->start_time+141 || e->after_time!=old->start_time+149 ||
           e->before_turns!=old->start_turns+141 || e->after_turns!=old->start_turns+149)return IVN_INVALID;
        admitted|=1u<<e->fixture;
    }
    IvnResult z=ivn_journal_reserve(journal,w,0);if(z!=IVN_OK)return z;
    if(journal->capacity!=512 || w->event_count || w->port_pending.active || w->exmem.profile ||
       w->now!=old->start_time || w->turns!=old->start_turns || journal->count!=old->start_history ||
       w->cpu[1].delay_used!=old->start_delay || old->run.retired_count!=141)return IVN_INVALID;
    for(unsigned c=0;c<2;++c) {
        z=expect_cpu(w,c,&old->start[c],w);if(z!=IVN_OK)return z;
        if(w->cpu[c].steps!=old->start_steps[c] || w->cpu[c].memory_ops!=old->start_memory[c] ||
           !w->cpu[c].halted || w->cpu[c].blocked || w->cpu[c].deadline)return IVN_INVALID;
        if(w->cpu[c].steps>UINT64_MAX-4096 || w->cpu[c].memory_ops>UINT64_MAX-4096)return IVN_LIMIT;
    }
    if(w->now>UINT64_MAX-4096 || w->turns>UINT64_MAX-4096 || w->cpu[1].delay_used>UINT64_MAX-old->max_ticks)return IVN_LIMIT;
    /* One approved origin before all forks. No resetting any budget at141. */
    for(unsigned c=0;c<2;++c){w->cpu[c].halted=0;w->cpu[c].step_limit=w->cpu[c].steps+4096;w->cpu[c].memory_limit=w->cpu[c].memory_ops+4096;}
    w->time_limit=w->now+4096;w->turn_limit=w->turns+4096;w->port_delay.max_ticks=old->max_ticks;w->cpu[1].delay_limit=w->cpu[1].delay_used+old->max_ticks;
    IvnStateCopy origin={0};z=ivn_state_copy(&origin,w,journal);if(z!=IVN_OK)return z;
    unsigned seen=0;
    for(size_t k=0;k<count;++k) {
        const IvnExmemObservation* e=observations+k;
        if(e->fixture>3 || (seen&(1u<<e->fixture)) || e->case_index!=old->run.case_index || e->first!=old->run.first ||
           e->quantum!=old->run.quantum || e->checkpoint_pc!=old->stop_pc){z=IVN_INVALID;break;}seen|=1u<<e->fixture;
        IvnStateCopy actual={0},before={0},after={0};
        z=ivn_state_copy(&actual,&origin.world,&origin.journal);
        if(z==IVN_OK)z=views(&before,&after,&origin,old,e);
        Extension x={0};x.bridge=*b;x.bridge.world=&actual.world;x.old=old;x.observation=e;x.origin=&origin;
        x.before=&before;x.after=&after;x.original_log=original_log;
        if(z==IVN_OK) {
            IvnExmemStageCase p={1,e->case_index,e->first,e->quantum,e->fixture,e->checkpoint_pc,e->stop_pc,{0},e->parameters,
                &before.world,&after.world,&before.journal,&after.journal};memcpy(p.words,e->words,sizeof(p.words));
            const IvnNativeStep steps[2]={extension_step,extension_step};z=ivn_run_exmem_stage(&actual.world,steps,&x,&actual.journal,&p);
            if(z==IVN_DONE) {
                if(x.cursor!=149 || x.producer!=1 || x.consumer!=1 || x.request!=1 || x.checkpoint!=1)z=IVN_INVALID;
                for(unsigned c=0;c<2 && z==IVN_DONE;++c) {
                    uint32_t hash=b->path_hash[c];for(unsigned j=0;j<141;++j)if(old->run.retired[j].cpu==c)hash=(hash^old->run.retired[j].pc)*16777619u;
                    if(!c)for(unsigned j=0;j<8;++j)hash=(hash^(e->checkpoint_pc+4*j))*16777619u;
                    if(x.bridge.path_hash[c]!=hash || x.bridge.compiled_instructions[c]!=b->compiled_instructions[c]+(c?21:128))z=IVN_INVALID;
                }
                if(z==IVN_DONE)z=ivn_state_guards(&actual);
                if(z==IVN_OK)printf("%s_EXMEM_CASE_PASS case=%u first=%u quantum=%u fixture=%u steps=149 cpu0=128 cpu1=21 io=4 history=%zu now=%llu deadline=%llu pending=1\n",
                    original_log?"NATIVE":"AUTHORED",e->case_index,e->first,e->quantum,e->fixture,actual.journal.count,
                    (unsigned long long)actual.world.now,(unsigned long long)actual.world.cpu[1].deadline);
                if(z==IVN_OK && continuation) {
                    z=continuation(&actual,&x.bridge,e,continuation_arg);
                    if(z==IVN_OK && x.bridge.world!=&actual.world)z=IVN_INVALID;
                    if(z==IVN_OK)z=ivn_state_guards(&actual);
                }
            }
        }
        ivn_state_release(&actual);ivn_state_release(&before);ivn_state_release(&after);
        if(z!=IVN_OK)break;
    }
    if(z==IVN_OK && seen!=15)z=IVN_INVALID;
    if(z==IVN_OK)z=ivn_state_equal(w,journal,&origin.world,&origin.journal);
    ivn_state_release(&origin);return z;
}
IvnResult ivn_exmem_extend_actual(IvnWorld* w,IvnArmBridge* b,IvnEventJournal* j,const IvnPostSyncCase* old,
                                const IvnExmemObservation* e,size_t n,unsigned log) {
    return extend(w,b,j,old,e,n,log,NULL,NULL);
}
IvnResult ivn_exmem_extend_with_continuation(IvnWorld* w,IvnArmBridge* b,IvnEventJournal* j,const IvnPostSyncCase* old,
    const IvnExmemObservation* e,size_t n,unsigned log,IvnExmemContinuation hook,void* arg) {
    if(!hook)return IVN_INVALID;
    return extend(w,b,j,old,e,n,log,hook,arg);
}
