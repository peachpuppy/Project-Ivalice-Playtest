/* Original bounded protocol support for authored native callbacks.
 * No instruction decoder, interpreter, BIOS implementation or host sleep. */
#include "ivalice_native_context.h"
#include <string.h>

static int bank(uint32_t mode) { return mode==31?0:mode==18?1:mode==19?2:-1; }
static int span(uint32_t a,uint32_t n) { return n && (uint64_t)a+n<=UINT64_C(0x100000000); }
static int overlap(uint32_t a,uint32_t n,uint32_t b,uint32_t m) { return (uint64_t)a<b+(uint64_t)m && (uint64_t)b<a+(uint64_t)n; }
/* Validate multiplication and half-open host ranges before dereferencing any
 * descriptors. This checks representable spans, not host allocation ownership. */
static int host_span(const void* p,size_t count,size_t unit,size_t* extent) {
    if(!unit || count>SIZE_MAX/unit)return 0;
    size_t n=count*unit;
    if(n && (!p || n>UINTPTR_MAX-(uintptr_t)p))return 0;
    if(extent)*extent=n;
    return 1;
}
static int host_overlap(const void* a,size_t n,const void* b,size_t m) {
    if(!n || !m)return 0;
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    if(n>UINTPTR_MAX-x || m>UINTPTR_MAX-y)return 1;
    return x<y+m && y<x+n;
}
IvnResult ivn_validate(const IvnWorld* w) {
    size_t regions_size,maps_size,targets_size;
    if(!host_span(w,1,sizeof(*w),NULL))return IVN_INVALID;
    if(!host_span(w->regions,w->region_count,sizeof(*w->regions),&regions_size) ||
       !host_span(w->maps,w->map_count,sizeof(*w->maps),&maps_size) ||
       !host_span(w->targets,w->target_count,sizeof(*w->targets),&targets_size) ||
       host_overlap(w,sizeof(*w),w->regions,regions_size) ||
       host_overlap(w,sizeof(*w),w->maps,maps_size) ||
       host_overlap(w,sizeof(*w),w->targets,targets_size))return IVN_INVALID;
    if(!w->regions || !w->maps || !w->region_count || !w->map_count ||
       (w->target_count && !w->targets) || w->event_limit>IVN_MAX_EVENTS || !w->event_limit ||
       w->event_count>w->event_limit || !w->time_limit || w->now>w->time_limit ||
       !w->turn_limit || w->turns>w->turn_limit || w->next_cpu>1 || w->prepared>1 || w->external_quiescent!=1 ||
       !w->quantum[0] || !w->quantum[1] || w->quantum[0]>16 || w->quantum[1]>16 ||
       w->remaining>w->quantum[w->next_cpu] || ivalice_ipc_validate(&w->ipc)!=IVALICE_IPC_OK ||
       ivalice_exmem_validate(&w->exmem)!=IVALICE_EXMEM_OK)return IVN_INVALID;
    if(w->port_pending.active>1 || (w->delay.enabled && w->port_delay.version) ||
       (w->port_delay.version && (w->port_delay.version!=IVN_PORT_DELAY_V1 ||
        w->port_delay.cpu!=1 || w->port_delay.mode!=31 || w->port_delay.thumb!=1 ||
        (w->port_delay.pc&1u) || w->port_delay.pc>UINT32_MAX-4u ||
        w->port_delay.instruction!=0xdf03u || !w->port_delay.max_ticks || w->port_delay.max_ticks>0x7fffffffu)) ||
       (w->port_pending.active && (!w->port_delay.version || !w->cpu[1].blocked || !w->cpu[1].deadline)) ||
       (w->port_delay.version && w->cpu[1].deadline && !w->port_pending.active))return IVN_INVALID;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=&w->regions[i];
        if(!span(r->physical,r->size) || !host_span(r->bytes,r->size,1,NULL) ||
           !host_span(r->state,r->size,1,NULL) || !host_span(r->permissions,r->size,1,NULL) ||
           host_overlap(w,sizeof(*w),r->bytes,r->size) || host_overlap(w,sizeof(*w),r->state,r->size) ||
           host_overlap(w,sizeof(*w),r->permissions,r->size))return IVN_INVALID;
        for(size_t j=0;j<i;++j)if(overlap(r->physical,r->size,w->regions[j].physical,w->regions[j].size))return IVN_INVALID;
    }
    for(size_t i=0;i<w->map_count;++i) {
        const IvnMap* m=&w->maps[i];
        if(m->cpu>1 || !span(m->guest,m->size) || !span(m->physical,m->size) || !m->permissions || m->permissions&~7u)return IVN_INVALID;
        int found=0;
        for(size_t j=0;j<w->region_count;++j)if(m->physical>=w->regions[j].physical && (uint64_t)m->physical+m->size<=(uint64_t)w->regions[j].physical+w->regions[j].size)++found;
        if(found!=1)return IVN_INVALID;
        for(size_t j=0;j<i;++j)if(m->cpu==w->maps[j].cpu && overlap(m->guest,m->size,w->maps[j].guest,w->maps[j].size))return IVN_INVALID;
    }
    for(unsigned c=0;c<2;++c) {
        const IvaliceNativeCpuContext* p=&w->cpu[c];
        if(p->id!=c || p->known&~0xffffu || p->flags_known&~IVN_FLAGS || bank(p->cpsr&31)<0 ||
           (p->cpsr&~(IVN_FLAGS|0xffu)) || !p->frame_limit || p->frame_limit>IVN_MAX_FRAMES ||
           p->depth>p->frame_limit || p->blocked>1 || p->halted>1 || (p->blocked && p->halted) ||
           !p->step_limit || p->steps>p->step_limit || !p->memory_limit || p->memory_ops>p->memory_limit ||
           !p->delay_limit || p->delay_used>p->delay_limit || (p->deadline && (c!=1 || !p->blocked)))return IVN_INVALID;
        for(unsigned b=0;b<3;++b)if(p->banks[b].known&~3u || p->banks[b].spsr_known>1 ||
            p->banks[b].low>=p->banks[b].high || (p->banks[b].low|p->banks[b].high)&3u ||
            ((p->banks[b].known&1) && ((p->banks[b].sp&3u) || p->banks[b].sp<p->banks[b].low || p->banks[b].sp>p->banks[b].high)))return IVN_INVALID;
        const IvnBank* active=&p->banks[bank(p->cpsr&31)];
        if((p->known&0x2000u) && ((p->r[13]&3u) || p->r[13]<active->low || p->r[13]>active->high))return IVN_INVALID;
    }
    return IVN_OK;
}
static IvnResult ready(const IvnWorld* w,unsigned c) {
    IvnResult r=ivn_validate(w);if(r!=IVN_OK)return r;
    if(!w->prepared)return IVN_INVALID;
    if(c>1)return IVN_INVALID;
    if(w->cpu[c].blocked)return IVN_BLOCKED;
    if(w->cpu[c].halted)return IVN_DONE;
    if(w->ipc.master_enable[c])return IVN_UNSUPPORTED;
    return IVN_OK;
}
static IvnResult event_room(const IvnWorld* w,unsigned n) { return n>w->event_limit-w->event_count?IVN_LIMIT:IVN_OK; }
static void event(IvnWorld* w,unsigned kind,unsigned c,uint32_t pc,uint32_t a,uint32_t b) {
    w->events[w->event_count++]=(IvnEvent){kind,c,pc,a,b,w->now};
}
static IvnResult locate(const IvnWorld* w,unsigned c,uint32_t a,uint32_t n,unsigned permission,IvnRegion** region,uint32_t* offset) {
    if(!span(a,n))return IVN_MEMORY;
    const IvnMap* m=NULL;
    for(size_t i=0;i<w->map_count;++i)if(w->maps[i].cpu==c && a>=w->maps[i].guest && (uint64_t)a+n<=(uint64_t)w->maps[i].guest+w->maps[i].size)m=&w->maps[i];
    if(!m || (m->permissions&permission)!=permission)return IVN_MEMORY;
    uint32_t p=m->physical+(a-m->guest);
    for(size_t i=0;i<w->region_count;++i) {
        IvnRegion* r=&w->regions[i];
        if(p>=r->physical && (uint64_t)p+n<=(uint64_t)r->physical+r->size) {
            uint32_t off=p-r->physical;
            for(uint32_t j=0;j<n;++j)if((r->permissions[off+j]&permission)!=permission || r->permissions[off+j]&~7u ||
                ((permission&IVN_W) && (r->permissions[off+j]&IVN_X)))return IVN_MEMORY;
            for(uint32_t j=0;j<n;++j)if(r->state[off+j]>IVN_SCRATCH)return IVN_INVALID;
            *region=r;*offset=off;return IVN_OK;
        }
    }
    return IVN_MEMORY;
}
static IvnResult peek(const IvnWorld* w,unsigned c,uint32_t a,unsigned n,int execute,uint32_t* value) {
    if((n!=1 && n!=2 && n!=4) || a&(n-1))return IVN_MEMORY;
    IvnRegion* r;uint32_t off,v=0;IvnResult z=locate(w,c,a,n,execute?IVN_X:IVN_R,&r,&off);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<n;++i)if(r->state[off+i]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
    for(unsigned i=0;i<n;++i)v|=(uint32_t)r->bytes[off+i]<<(8*i);
    *value=v;return IVN_OK;
}
IvnResult ivn_read_reg(const IvnWorld* w,unsigned c,unsigned r,uint32_t* value) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;if(r>15 || !value)return IVN_INVALID;
    if(!(w->cpu[c].known&(1u<<r)))return IVN_UNKNOWN_VALUE;
    *value=w->cpu[c].r[r];return IVN_OK;
}
IvnResult ivn_write_reg(IvnWorld* w,unsigned c,unsigned r,uint32_t value) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;if(r>=15)return IVN_UNSUPPORTED;
    IvaliceNativeCpuContext* p=&w->cpu[c];
    if(r==13) { IvnBank* b=&p->banks[bank(p->cpsr&31)];if(value&3u || value<b->low || value>b->high)return IVN_MEMORY; }
    p->r[r]=value;p->known|=1u<<r;return IVN_OK;
}
IvnResult ivn_read_flags(const IvnWorld* w,unsigned c,uint32_t mask,uint32_t* value) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;if(!mask || mask&~IVN_FLAGS || !value)return IVN_INVALID;
    if((w->cpu[c].flags_known&mask)!=mask)return IVN_UNKNOWN_VALUE;
    *value=w->cpu[c].cpsr&mask;return IVN_OK;
}
IvnResult ivn_write_flags(IvnWorld* w,unsigned c,uint32_t mask,uint32_t value) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;if(!mask || mask&~IVN_FLAGS || value&~mask)return IVN_INVALID;
    w->cpu[c].cpsr=(w->cpu[c].cpsr&~mask)|value;w->cpu[c].flags_known|=mask;return IVN_OK;
}
IvnResult ivn_read_memory(IvnWorld* w,unsigned c,uint32_t a,unsigned n,int execute,uint32_t* value) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;if(!value || (execute!=0 && execute!=1))return IVN_INVALID;
    if(w->cpu[c].memory_ops>=w->cpu[c].memory_limit)return IVN_LIMIT;
    uint32_t v;z=peek(w,c,a,n,execute,&v);if(z!=IVN_OK)return z;
    ++w->cpu[c].memory_ops;*value=v;return IVN_OK;
}
IvnResult ivn_write_memory(IvnWorld* w,unsigned c,uint32_t a,unsigned n,uint32_t v) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    if((n!=1 && n!=2 && n!=4) || a&(n-1))return IVN_MEMORY;
    if(w->cpu[c].memory_ops>=w->cpu[c].memory_limit)return IVN_LIMIT;
    IvnRegion* r;uint32_t off;z=locate(w,c,a,n,IVN_W,&r,&off);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<n;++i) { r->bytes[off+i]=(uint8_t)(v>>(8*i));r->state[off+i]=IVN_KNOWN; }
    ++w->cpu[c].memory_ops;return IVN_OK;
}
IvnResult ivn_check_exchange(const IvnWorld* w,unsigned c,uint32_t a,unsigned n) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    const IvaliceNativeCpuContext* p=&w->cpu[c];
    if((p->cpsr&63u)!=31u || (a>=0x04000000u && a<0x05000000u))return IVN_UNSUPPORTED;
    if((n!=1 && n!=4) || a&(n-1))return IVN_MEMORY;
    if(!(p->known&0x8000u))return IVN_UNKNOWN_VALUE;
    if(p->memory_limit-p->memory_ops<2)return IVN_LIMIT;
    IvnRegion *data,*code;uint32_t off,pc_off;
    z=locate(w,c,a,n,IVN_R|IVN_W,&data,&off);if(z!=IVN_OK)return z;
    z=locate(w,c,p->r[15],4,IVN_R,&code,&pc_off);if(z!=IVN_OK)return z;
    if(data==code && overlap(off,n,pc_off,4))return IVN_MEMORY;
    for(unsigned j=0;j<n;++j)if(data->state[off+j]!=IVN_KNOWN)return IVN_UNKNOWN_VALUE;
    return IVN_OK;
}
IvnResult ivn_mode_switch(IvnWorld* w,unsigned c,uint32_t control) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;IvaliceNativeCpuContext* p=&w->cpu[c];
    int before=bank(p->cpsr&31),after=bank(control&31);
    if(after<0 || control&~255u || ((control^p->cpsr)&0x20))return IVN_UNSUPPORTED;
    if(before==after) { p->cpsr=(p->cpsr&~255u)|control;return IVN_OK; }
    p->banks[before].sp=p->r[13];p->banks[before].lr=p->r[14];p->banks[before].known=(p->known>>13)&3u;
    p->r[13]=p->banks[after].sp;p->r[14]=p->banks[after].lr;
    p->known=(p->known&~0x6000u)|(p->banks[after].known<<13);p->cpsr=(p->cpsr&~255u)|control;return IVN_OK;
}
static IvnResult target(const IvnWorld* w,unsigned c,uint32_t tag) {
    uint32_t pc=tag&~1u,t=tag&1u,dummy;
    if((!t && (pc&3u)))return IVN_UNSUPPORTED;
    for(size_t i=0;i<w->target_count;++i)if(w->targets[i].cpu==c && w->targets[i].pc==pc && w->targets[i].thumb==t && w->targets[i].mode==(w->cpu[c].cpsr&31))return peek(w,c,pc,t?2:4,1,&dummy);
    return IVN_UNSUPPORTED;
}
IvnResult ivn_call(IvnWorld* w,unsigned c,uint32_t tag,uint32_t ret) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;IvaliceNativeCpuContext* p=&w->cpu[c];
    if((p->known&0xa000u)!=0xa000u)return IVN_UNKNOWN_VALUE;
    if((tag&1u)!=((p->cpsr>>5)&1u))return IVN_UNSUPPORTED;
    if((uint64_t)p->r[15]+4!=ret || (ret&((p->cpsr&32)?1u:3u)))return IVN_RETURN;
    z=target(w,c,tag);if(z!=IVN_OK)return z;z=target(w,c,ret|((p->cpsr>>5)&1u));if(z!=IVN_OK)return z;
    if(p->depth>=p->frame_limit || event_room(w,1)!=IVN_OK)return IVN_LIMIT;
    p->frames[p->depth++]=(IvnFrame){c,ret|((p->cpsr>>5)&1u),p->cpsr&31,p->r[13]};
    event(w,IVN_CALL,c,p->r[15],tag,ret);p->r[14]=p->frames[p->depth-1].tag;p->known|=0x4000;
    p->r[15]=tag&~1u;return IVN_OK;
}
IvnResult ivn_tail(IvnWorld* w,unsigned c,uint32_t tag) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;z=target(w,c,tag);if(z!=IVN_OK)return z;
    if(event_room(w,1)!=IVN_OK)return IVN_LIMIT;
    IvaliceNativeCpuContext* p=&w->cpu[c];event(w,IVN_TAIL,c,p->r[15],tag,0);
    p->r[15]=tag&~1u;p->known|=0x8000;p->cpsr=(p->cpsr&~32u)|((tag&1u)<<5);return IVN_OK;
}
IvnResult ivn_return_to(IvnWorld* w,unsigned c,uint32_t tag) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;IvaliceNativeCpuContext* p=&w->cpu[c];
    if(!p->depth)return IVN_RETURN;
    if((w->delay.enabled && p->r[15]==w->delay.pc) ||
       (w->port_delay.version && c==w->port_delay.cpu && p->r[15]==w->port_delay.pc))return IVN_RETURN;
    if(!(p->known&0x2000))return IVN_UNKNOWN_VALUE;
    IvnFrame* f=&p->frames[p->depth-1];
    if(f->cpu!=c || f->tag!=tag || f->sp!=p->r[13] || f->mode!=(p->cpsr&31))return IVN_RETURN;
    z=target(w,c,f->tag);if(z!=IVN_OK)return z;if(event_room(w,1)!=IVN_OK)return IVN_LIMIT;
    event(w,IVN_RETURNED,c,p->r[15],f->tag,p->depth);p->r[15]=f->tag&~1u;p->cpsr=(p->cpsr&~32u)|((f->tag&1u)<<5);
    --p->depth;return IVN_OK;
}
IvnResult ivn_bx_return(IvnWorld* w,unsigned c) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    if(!w->cpu[c].depth || (w->delay.enabled && w->cpu[c].r[15]==w->delay.pc))return IVN_RETURN;
    if(!(w->cpu[c].known&0x4000))return IVN_UNKNOWN_VALUE;
    return ivn_return_to(w,c,w->cpu[c].r[14]);
}
static IvnResult stack_word(IvnWorld* w,unsigned c,uint32_t a,IvnRegion** r,uint32_t* off) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    const IvaliceNativeCpuContext* p=&w->cpu[c];const IvnBank* b=&p->banks[bank(p->cpsr&31)];
    if(!(p->known&0x2000))return IVN_UNKNOWN_VALUE;
    if((a&3u) || a<b->low || (uint64_t)a+4>b->high)return IVN_MEMORY;
    if(p->memory_ops>=p->memory_limit)return IVN_LIMIT;
    return locate(w,c,a,4,IVN_W,r,off);
}
IvnResult ivn_stack_save_unknown(IvnWorld* w,unsigned c,uint32_t a) {
    IvnRegion* r;uint32_t off;IvnResult z=stack_word(w,c,a,&r,&off);if(z!=IVN_OK)return z;
    memset(r->state+off,IVN_OPAQUE,4);++w->cpu[c].memory_ops;return IVN_OK;
}
IvnResult ivn_stack_restore_unknown(IvnWorld* w,unsigned c,uint32_t a,unsigned reg) {
    if(reg>14 || reg==13)return IVN_UNSUPPORTED;
    IvnRegion* r;uint32_t off;IvnResult z=stack_word(w,c,a,&r,&off);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<4;++i)if(r->state[off+i]!=IVN_OPAQUE)return IVN_UNKNOWN_VALUE;
    z=locate(w,c,a,4,IVN_R,&r,&off);if(z!=IVN_OK)return z;
    w->cpu[c].known&=~(1u<<reg);w->cpu[c].r[reg]=0;++w->cpu[c].memory_ops;return IVN_OK;
}
IvnResult ivn_check_instruction(const IvnWorld* w,unsigned c,uint32_t a,unsigned n,uint32_t word) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    if(n!=2 && n!=4)return IVN_UNSUPPORTED;
    uint32_t value;z=peek(w,c,a,n,0,&value);if(z!=IVN_OK)return z;
    if(value!=word)return IVN_MEMORY;
    int executable=0;
    for(size_t i=0;i<w->map_count;++i) {
        const IvnMap* m=&w->maps[i];
        if(m->cpu==c && a>=m->guest && (uint64_t)a+n<=(uint64_t)m->guest+m->size && (m->permissions&IVN_X))executable=1;
    }
    if(!executable)return IVN_MEMORY;
    return IVN_OK;
}
IvnResult ivn_admit_instruction(IvnWorld* w,unsigned c,uint32_t a,unsigned n,uint32_t word) {
    IvnResult z=ivn_check_instruction(w,c,a,n,word);if(z!=IVN_OK)return z;
    IvnRegion* r;uint32_t off;z=locate(w,c,a,n,IVN_R,&r,&off);if(z!=IVN_OK)return z;
    /* Evidence supplies the candidate word; only these verified initialized
     * bytes become immutable executable bytes, through every physical alias. */
    for(unsigned i=0;i<n;++i)r->permissions[off+i]=IVN_R|IVN_X;
    return IVN_OK;
}
IvnResult ivn_admit_arm_word(IvnWorld* w,unsigned c,uint32_t a,uint32_t word) {
    return ivn_admit_instruction(w,c,a,4,word);
}
static IvnResult scratch_history(const IvnWorld* w,unsigned c) {
    const IvnBank* svc=&w->cpu[c].banks[2];
    if(!(svc->known&1u))return IVN_UNKNOWN_VALUE;
    if(svc->sp!=svc->high)return IVN_MEMORY; /* Existing bank use is not free scratch. */
    for(unsigned owner=0;owner<2;++owner)for(unsigned i=0;i<w->cpu[owner].depth;++i) {
        const IvnFrame* f=&w->cpu[owner].frames[i];int b=bank(f->mode);
        if(f->cpu!=owner || b<0 || (f->sp&3u) || f->sp<w->cpu[owner].banks[b].low || f->sp>w->cpu[owner].banks[b].high)return IVN_RETURN;
        if(owner==c && b==2)return IVN_MEMORY; /* All ordered older SVC frames, not only the caller. */
    }
    return IVN_OK;
}
static IvnResult scratch(const IvnWorld* w,unsigned c,uint32_t a,uint32_t n,IvnRegion** region,uint32_t* offset) {
    IvnResult z=locate(w,c,a,n,IVN_W,region,offset);if(z!=IVN_OK)return z;
    uint32_t physical=(*region)->physical+*offset;
    for(unsigned peer=0;peer<2;++peer)for(unsigned b=0;b<3;++b) {
        if(peer==c && b==2)continue;
        const IvnBank* k=&w->cpu[peer].banks[b];uint32_t low=k->low,high=k->high;
        if(peer==c && b==0)low=w->cpu[c].r[13];
        if(low==high)continue;
        IvnRegion* other;uint32_t off;z=locate(w,peer,low,high-low,IVN_W,&other,&off);if(z!=IVN_OK)return z;
        if(overlap(physical,n,other->physical+off,high-low))return IVN_MEMORY;
    }
    for(unsigned owner=0;owner<2;++owner)for(unsigned i=0;i<w->cpu[owner].depth;++i) {
        const IvnFrame* f=&w->cpu[owner].frames[i];uint32_t high=w->cpu[owner].banks[bank(f->mode)].high;
        if(f->sp==high)continue;
        IvnRegion* live;uint32_t off;z=locate(w,owner,f->sp,high-f->sp,IVN_W,&live,&off);if(z!=IVN_OK)return z;
        if(overlap(physical,n,live->physical+off,high-f->sp))return IVN_MEMORY;
    }
    return IVN_OK;
}
IvnResult ivn_prepare(IvnWorld* w) {
    IvnResult z=ivn_validate(w);if(z!=IVN_OK)return z;
    if(w->prepared || w->turns || w->event_count)return IVN_INVALID;
    if(w->delay.enabled) {
        z=scratch_history(w,1);if(z!=IVN_OK)return z;
        const IvnDelaySite* d=&w->delay;const IvaliceNativeCpuContext* p=&w->cpu[1];
        if(d->cpu!=1 || d->mode!=31 || (p->cpsr&31)!=31 || !(p->known&0x2000) ||
           d->supervisor_low!=p->banks[2].low || d->supervisor_size!=p->banks[2].high-p->banks[2].low ||
           d->system_low!=p->banks[0].low || (uint64_t)d->system_low+d->system_size!=p->r[13])return IVN_MEMORY;
        IvnRegion *sr,*ur;uint32_t so,uo;
        z=scratch(w,1,d->supervisor_low,d->supervisor_size,&sr,&so);if(z!=IVN_OK)return z;
        z=scratch(w,1,d->system_low,d->system_size,&ur,&uo);if(z!=IVN_OK)return z;
        if(overlap(sr->physical+so,d->supervisor_size,ur->physical+uo,d->system_size))return IVN_MEMORY;
        memset(sr->state+so,IVN_SCRATCH,d->supervisor_size);memset(ur->state+uo,IVN_SCRATCH,d->system_size);
    }
    w->prepared=1;return IVN_OK;
}
IvnResult ivn_delay_begin(IvnWorld* w,unsigned c,uint32_t service) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;IvaliceNativeCpuContext* p=&w->cpu[c];const IvnDelaySite* d=&w->delay;
    if(!d->enabled || c!=1 || d->cpu!=c || service!=3 || d->pc!=p->r[15] || d->thumb!=((p->cpsr>>5)&1u) || d->mode!=31 || (p->cpsr&31)!=31)return IVN_UNSUPPORTED;
    if((p->known&0xe001u)!=0xe001u)return IVN_UNKNOWN_VALUE;
    uint32_t duration=p->r[0],instruction;
    if(!duration || duration>0x7fffffff)return IVN_UNSUPPORTED;
    if(duration>p->delay_limit-p->delay_used || duration>w->time_limit-w->now || event_room(w,1)!=IVN_OK)return IVN_LIMIT;
    unsigned length=d->thumb?2:4;z=peek(w,c,d->pc,length,1,&instruction);if(z!=IVN_OK)return z;
    if(instruction!=d->instruction || instruction!=(d->thumb?0xdf03u:0xef030000u))return IVN_UNSUPPORTED;
    if(!p->depth || p->frames[p->depth-1].cpu!=c || p->frames[p->depth-1].mode!=31 || p->frames[p->depth-1].tag!=p->r[14] || p->frames[p->depth-1].sp<p->r[13])return IVN_RETURN;
    if(!(p->banks[2].known&1u))return IVN_UNKNOWN_VALUE;
    z=scratch_history(w,c);if(z!=IVN_OK)return z;
    if(d->supervisor_low!=p->banks[2].low || d->supervisor_size!=p->banks[2].high-p->banks[2].low ||
       d->system_low!=p->banks[0].low || p->r[13]<d->system_low || p->r[13]-d->system_low>d->system_size)return IVN_MEMORY;
    uint32_t system_free=p->r[13]-d->system_low;
    IvnRegion *sr,*ur;uint32_t so,uo;
    z=scratch(w,c,d->supervisor_low,d->supervisor_size,&sr,&so);if(z!=IVN_OK)return z;
    z=scratch(w,c,d->system_low,system_free,&ur,&uo);if(z!=IVN_OK)return z;
    if(overlap(sr->physical+so,d->supervisor_size,ur->physical+uo,system_free))return IVN_MEMORY;
    /* Scratch invalidation is the declared functional abstraction, never a BIOS
     * footprint assertion. No bytes, queue words or interrupt latches change. */
    memset(sr->state+so,IVN_SCRATCH,d->supervisor_size);memset(ur->state+uo,IVN_SCRATCH,system_free);
    event(w,IVN_DELAY_BEGIN,c,p->r[15],duration,0);p->blocked=1;p->deadline=w->now+duration;
    p->continuation=p->r[15]+length;p->delay_used+=duration;return IVN_OK;
}
IvnResult ivn_port_delay_check(const IvnWorld* w,unsigned c,uint32_t service) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    const IvnPortDelaySite* d=&w->port_delay;const IvaliceNativeCpuContext* p=&w->cpu[c];
    if(d->version!=IVN_PORT_DELAY_V1 || c!=1 || service!=3 ||
       d->cpu!=c || p->r[15]!=d->pc || (p->cpsr&63u)!=63u || w->port_pending.active)return IVN_UNSUPPORTED;
    if((p->known&0xe001u)!=0xe001u)return IVN_UNKNOWN_VALUE;
    if(!p->r[0] || p->r[0]>0x7fffffffu)return IVN_UNSUPPORTED;
    if(p->r[0]>d->max_ticks || p->r[0]>p->delay_limit-p->delay_used ||
       p->r[0]>w->time_limit-w->now || event_room(w,2)!=IVN_OK || p->steps>=p->step_limit)return IVN_LIMIT;
    z=ivn_check_instruction(w,c,d->pc,2,0xdf03);if(z!=IVN_OK)return z;
    z=ivn_check_instruction(w,c,d->pc+2,2,0x4770);if(z!=IVN_OK)return z;
    if(!p->depth)return IVN_RETURN;
    const IvnFrame* caller=&p->frames[p->depth-1];
    if(caller->cpu!=c || caller->mode!=31 || caller->tag!=p->r[14] || caller->sp!=p->r[13])return IVN_RETURN;
    if(p->r[14]&1u)return IVN_UNSUPPORTED; /* V1's admitted wrapper returns to ARM. */
    z=target(w,c,p->r[14]);if(z!=IVN_OK)return z;
    for(unsigned i=0;i<p->depth;++i) {
        const IvnFrame* f=&p->frames[i];int b=bank(f->mode);
        if(f->cpu!=c || b<0 || (f->sp&3u) || f->sp<p->banks[b].low || f->sp>p->banks[b].high)return IVN_RETURN;
        /* This API deliberately invalidates SVC LR/status. It cannot cross an
         * older live SVC frame that might still depend on those values. */
        if(b==2)return IVN_UNSUPPORTED;
    }
    return IVN_OK;
}
IvnResult ivn_port_delay_begin(IvnWorld* w,unsigned c,uint32_t service) {
    IvnResult z=ivn_port_delay_check(w,c,service);if(z!=IVN_OK)return z;
    IvaliceNativeCpuContext* p=&w->cpu[c];IvnPortDelayPending* q=&w->port_pending;
    q->active=1;q->depth=p->depth;q->sp=p->r[13];q->lr=p->r[14];q->control=p->cpsr&255u;
    memcpy(q->frames,p->frames,p->depth*sizeof(IvnFrame));
    event(w,IVN_DELAY_BEGIN,c,p->r[15],p->r[0],IVN_PORT_DELAY_V1);
    p->blocked=1;p->deadline=w->now+p->r[0];p->continuation=p->r[15]+2;p->delay_used+=p->r[0];
    return IVN_OK;
}
IvnResult ivn_advance(IvnWorld* w,uint64_t time) {
    IvnResult z=ivn_validate(w);if(z!=IVN_OK)return z;
    if(time<w->now || time>w->time_limit)return IVN_LIMIT;
    unsigned count=0;for(unsigned c=0;c<2;++c)if(w->cpu[c].blocked && w->cpu[c].deadline && w->cpu[c].deadline<=time)++count;
    if(event_room(w,count)!=IVN_OK)return IVN_LIMIT;
    if(w->port_pending.active) {
        const IvaliceNativeCpuContext* p=&w->cpu[1];const IvnPortDelayPending* q=&w->port_pending;
        if(p->r[15]!=w->port_delay.pc || p->continuation!=w->port_delay.pc+2 ||
           p->depth!=q->depth || p->r[13]!=q->sp || p->r[14]!=q->lr ||
           (p->cpsr&255u)!=q->control || (p->known&0xe000u)!=0xe000u ||
           memcmp(p->frames,q->frames,p->depth*sizeof(IvnFrame)))return IVN_RETURN;
    }
    /* Exact deadline completion precedes further native callback dispatch. */
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext* p=&w->cpu[c];if(!p->blocked || !p->deadline || p->deadline>time)continue;
        w->now=p->deadline;event(w,IVN_DELAY_END,c,p->r[15],p->continuation,0);
        p->r[15]=p->continuation;p->known&=~0x100fu;p->flags_known=0;p->banks[2].known&=~2u;p->banks[2].spsr_known=0;
        p->blocked=0;p->deadline=0;
        if(c==1)w->port_pending.active=0;
    }
    w->now=time;return IVN_OK;
}
IvnResult ivn_ipc_access(IvnWorld* w,unsigned c,uint32_t a,unsigned n,int writing,uint32_t* value) {
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    if(!value || (writing!=0 && writing!=1))return IVN_INVALID;
    if(n!=1 && n!=2 && n!=4)return IVN_UNSUPPORTED;
    uint32_t v=*value&(n==1?0xffu:n==2?0xffffu:UINT32_MAX);
    if(writing && a==0x04000208 && v)return IVN_UNSUPPORTED;
    if(event_room(w,1)!=IVN_OK || w->cpu[c].memory_ops>=w->cpu[c].memory_limit)return IVN_LIMIT;
    IvaliceIpcState next=w->ipc;
    IvaliceIpcResult r=writing?ivalice_ipc_write(&next,c,a,n,v):ivalice_ipc_read(&next,c,a,n,&v);
    if(r!=IVALICE_IPC_OK)return r==IVALICE_IPC_LIMIT?IVN_LIMIT:IVN_UNSUPPORTED;
    w->ipc=next;++w->cpu[c].memory_ops;event(w,writing?IVN_IO_WRITE:IVN_IO_READ,c,w->cpu[c].r[15],a,v);
    if(!writing)*value=v;
    return IVN_OK;
}
IvnResult ivn_io_access(IvnWorld* w,unsigned c,uint32_t a,unsigned n,int writing,uint32_t* value) {
    if(a!=IVALICE_EXMEM_ADDRESS && a!=IVALICE_EXMEM_ADDRESS+1)return ivn_ipc_access(w,c,a,n,writing,value);
    IvnResult z=ready(w,c);if(z!=IVN_OK)return z;
    if(!value || (writing!=0 && writing!=1) || host_overlap(value,sizeof(*value),w,sizeof(*w)) ||
       host_overlap(value,sizeof(*value),w->regions,w->region_count*sizeof(*w->regions)) ||
       host_overlap(value,sizeof(*value),w->maps,w->map_count*sizeof(*w->maps)) ||
       host_overlap(value,sizeof(*value),w->targets,w->target_count*sizeof(*w->targets)))return IVN_INVALID;
    for(size_t i=0;i<w->region_count;++i) {
        const IvnRegion* r=&w->regions[i];
        if(host_overlap(value,sizeof(*value),r->bytes,r->size) || host_overlap(value,sizeof(*value),r->state,r->size) ||
           host_overlap(value,sizeof(*value),r->permissions,r->size))return IVN_INVALID;
    }
    IvaliceExmemState next=w->exmem;uint32_t v=writing?*value:0;
    IvaliceExmemResult r=writing?ivalice_exmem_write(&next,c,a,n,v):ivalice_exmem_read(&next,c,a,n,&v);
    if(r!=IVALICE_EXMEM_OK)return r==IVALICE_EXMEM_UNKNOWN_STATE?IVN_UNKNOWN_VALUE:
        r==IVALICE_EXMEM_INVALID_STATE?IVN_INVALID:IVN_UNSUPPORTED;
    if(event_room(w,1)!=IVN_OK || w->cpu[c].memory_ops>=w->cpu[c].memory_limit)return IVN_LIMIT;
    w->exmem=next;++w->cpu[c].memory_ops;event(w,writing?IVN_IO_WRITE:IVN_IO_READ,c,w->cpu[c].r[15],a,v);
    if(!writing)*value=v;
    return IVN_OK;
}
IvnResult ivn_run(IvnWorld* w,const IvnNativeStep steps[2],void* arg) {
    IvnResult z=ivn_validate(w);if(z!=IVN_OK)return z;if(!steps || !steps[0] || !steps[1])return IVN_INVALID;
    for(;;) {
        z=ivn_advance(w,w->now);if(z!=IVN_OK)return z;
        if(w->cpu[0].halted && w->cpu[1].halted)return IVN_DONE;
        unsigned c=w->next_cpu;
        if(w->cpu[c].blocked || w->cpu[c].halted) { c^=1u;w->next_cpu=c;w->remaining=0; }
        if(w->cpu[c].blocked || w->cpu[c].halted) {
            uint64_t next=UINT64_MAX;
            for(unsigned i=0;i<2;++i)if(w->cpu[i].blocked && w->cpu[i].deadline && w->cpu[i].deadline<next)next=w->cpu[i].deadline;
            if(next==UINT64_MAX)return IVN_BLOCKED;
            z=ivn_advance(w,next);if(z!=IVN_OK)return z;continue;
        }
        z=ready(w,c);if(z!=IVN_OK)return z;
        if(w->turns>=w->turn_limit || w->now>=w->time_limit || w->cpu[c].steps>=w->cpu[c].step_limit)return IVN_LIMIT;
        z=steps[c](w,c,arg);if(z!=IVN_OK)return z;
        ++w->cpu[c].steps;++w->turns;z=ivn_advance(w,w->now+1);if(z!=IVN_OK)return z;
        if(!w->remaining)w->remaining=w->quantum[c];
        if(!--w->remaining)w->next_cpu=c^1u;
    }
}
const char* ivn_result_name(IvnResult r) {
    static const char* names[]={"OK","DONE","BLOCKED","INVALID","UNSUPPORTED","UNKNOWN_VALUE","MEMORY","RETURN","LIMIT"};
    return (unsigned)r<sizeof(names)/sizeof(names[0])?names[r]:"INVALID_RESULT";
}
