/* Original implementation from documented register behavior; synchronous event
 * ordering only. No CPU scheduler, interrupt delivery, firmware or DS runner. */
#include "ivalice_ipc.h"
#define SEND_IRQ (1u<<17)
#define RECEIVE_IRQ (1u<<18)
IvaliceIpcResult ivalice_ipc_validate(const IvaliceIpcState* s) {
    if(!s || s->known!=IVALICE_IPC_KNOWN_ALL)return IVALICE_IPC_UNKNOWN_STATE;
    for(unsigned c=0;c<2;++c)
        if(s->count[c]>16 || s->head[c]>=16 || (s->control[c]&~0xc404u) ||
           (s->sync[c]&~0x4f00u) || s->master_enable[c]>1)return IVALICE_IPC_INVALID_STATE;
    if(!s->event_limit || s->events>s->event_limit)return IVALICE_IPC_INVALID_STATE;
    return IVALICE_IPC_OK;
}
static unsigned conditions(const IvaliceIpcState* s,unsigned c) {
    return ((s->control[c]&4u) && !s->count[c]?1u:0u)|
           ((s->control[c]&0x400u) && s->count[c^1]?2u:0u);
}
static void edges(IvaliceIpcState* s,const unsigned before[2]) {
    for(unsigned c=0;c<2;++c) {
        unsigned rise=conditions(s,c)&~before[c];
        if(rise&1)s->interrupt_flags[c]|=SEND_IRQ;
        if(rise&2)s->interrupt_flags[c]|=RECEIVE_IRQ;
    }
}
static IvaliceIpcResult access(IvaliceIpcState* s,unsigned c,uint32_t a,unsigned w,int writing,uint32_t v) {
    IvaliceIpcResult r=ivalice_ipc_validate(s);if(r!=IVALICE_IPC_OK)return r;
    if(c>1)return IVALICE_IPC_UNSUPPORTED;
    int valid=((a==0x04000180u || a==0x04000184u) && w==2) ||
              (a==0x04000208u && (w==2 || w==4)) ||
              ((a==0x04000210u || a==0x04000214u) && w==4) ||
              (writing?a==0x04000188u && w==4:a==0x04100000u && w==4);
    if(!valid)return IVALICE_IPC_UNSUPPORTED;
    if(writing && ((a==0x04000184u && (v&~0xc70fu)) ||
        (a==0x04000180u && (v&~0x6f0fu)) || (a==0x04000208u && v>1)))return IVALICE_IPC_UNSUPPORTED;
    if(s->events>=s->event_limit)return IVALICE_IPC_LIMIT;
    return IVALICE_IPC_OK;
}
IvaliceIpcResult ivalice_ipc_read(IvaliceIpcState* s,unsigned c,uint32_t a,unsigned w,uint32_t* value) {
    IvaliceIpcResult r=access(s,c,a,w,0,0);if(r!=IVALICE_IPC_OK)return r;
    if(!value)return IVALICE_IPC_UNSUPPORTED;
    unsigned before[2]={conditions(s,0),conditions(s,1)},peer=c^1;uint32_t v=0;
    if(a==0x04000184u)v=s->control[c]|(!s->count[c]?1u:0u)|(s->count[c]==16?2u:0u)|
        (!s->count[peer]?0x100u:0u)|(s->count[peer]==16?0x200u:0u);
    else if(a==0x04000180u)v=s->sync[c]|((s->sync[peer]>>8)&15u);
    else if(a==0x04000208u)v=s->master_enable[c];
    else if(a==0x04000210u)v=s->interrupt_enable[c];
    else if(a==0x04000214u)v=s->interrupt_flags[c];
    else if(s->count[peer]) {
        v=s->queue[peer][s->head[peer]];s->last_received[c]=v;
        if(s->control[c]&0x8000u) { s->head[peer]=(s->head[peer]+1)%16;--s->count[peer]; }
    } else { v=s->last_received[c];s->control[c]|=0x4000u; }
    edges(s,before);++s->events;*value=v;return IVALICE_IPC_OK;
}
IvaliceIpcResult ivalice_ipc_write(IvaliceIpcState* s,unsigned c,uint32_t a,unsigned w,uint32_t v) {
    IvaliceIpcResult r=access(s,c,a,w,1,v);if(r!=IVALICE_IPC_OK)return r;
    unsigned before[2]={conditions(s,0),conditions(s,1)},peer=c^1;
    if(a==0x04000184u) {
        if(v&8u) { s->count[c]=s->head[c]=0;s->last_received[peer]=0; }
        s->control[c]=(s->control[c]&0x4000u&~(v&0x4000u))|(v&0x8404u);
    } else if(a==0x04000180u) {
        s->sync[c]=v&0x4f00u;
        if((v&0x2000u) && (s->sync[peer]&0x4000u))s->interrupt_flags[peer]|=1u<<16;
    } else if(a==0x04000208u)s->master_enable[c]=v;
    else if(a==0x04000210u)s->interrupt_enable[c]=v;
    else if(a==0x04000214u)s->interrupt_flags[c]&=~v;
    else if(s->control[c]&0x8000u) {
        if(s->count[c]==16)s->control[c]|=0x4000u;
        else { s->queue[c][(s->head[c]+s->count[c])%16]=v;++s->count[c]; }
    }
    edges(s,before);++s->events;return IVALICE_IPC_OK;
}
int ivalice_ipc_irq_line(const IvaliceIpcState* s,unsigned c) {
    if(ivalice_ipc_validate(s)!=IVALICE_IPC_OK || c>1)return -1;
    return s->master_enable[c] && (s->interrupt_flags[c]&s->interrupt_enable[c])?1:0;
}
IvaliceIpcResult ivalice_ipc_write_raw(IvaliceIpcState* s,unsigned c,uint32_t a,unsigned w,uint32_t v) {
    if(a==0x04000208u && (w==2 || w==4))v&=1u;
    return ivalice_ipc_write(s,c,a,w,v);
}
