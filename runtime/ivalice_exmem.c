/* Independently written from documented field behavior; no upstream source.
 * Bits 13/14 are opaque supplied latches, not a claim about physical modes. */
#include "ivalice_exmem.h"
#define LOCAL UINT32_C(0x007f)
#define OWNERS UINT32_C(0x0880)
#define SHARED UINT32_C(0xe880)
#define RESERVED UINT32_C(0x1700)

IvaliceExmemResult ivalice_exmem_validate(const IvaliceExmemState* s) {
    if(!s)return IVALICE_EXMEM_INVALID_STATE;
    if(!s->profile)return (s->local_timing[0] || s->local_timing[1] || s->shared || s->cartridge_idle)?
        IVALICE_EXMEM_INVALID_STATE:IVALICE_EXMEM_OK;
    if(s->profile!=IVALICE_EXMEM_DS_IDLE_V1)return IVALICE_EXMEM_UNSUPPORTED;
    if((s->local_timing[0]|s->local_timing[1])&~LOCAL || s->shared&~SHARED)return IVALICE_EXMEM_INVALID_STATE;
    if(s->cartridge_idle!=1)return IVALICE_EXMEM_UNSUPPORTED;
    return IVALICE_EXMEM_OK;
}
IvaliceExmemResult ivalice_exmem_init(IvaliceExmemState* s,const IvaliceExmemParameters* p) {
    if(!s || !p)return IVALICE_EXMEM_INVALID_STATE;
    if(p->profile!=IVALICE_EXMEM_DS_IDLE_V1 || p->cartridge_idle!=1)return IVALICE_EXMEM_UNSUPPORTED;
    if((p->view[0]|p->view[1])&(~UINT32_C(0xffff)|RESERVED) ||
       (p->view[0]&SHARED)!=(p->view[1]&SHARED))return IVALICE_EXMEM_INVALID_STATE;
    IvaliceExmemState next={p->profile,{p->view[0]&LOCAL,p->view[1]&LOCAL},p->view[0]&SHARED,p->cartridge_idle};
    *s=next;return IVALICE_EXMEM_OK;
}
static IvaliceExmemResult access(const IvaliceExmemState* s,unsigned c,uint32_t a,unsigned n) {
    IvaliceExmemResult z=ivalice_exmem_validate(s);if(z!=IVALICE_EXMEM_OK)return z;
    if(!s->profile)return IVALICE_EXMEM_UNKNOWN_STATE;
    if(c>1 || a!=IVALICE_EXMEM_ADDRESS || n!=2)return IVALICE_EXMEM_UNSUPPORTED;
    return IVALICE_EXMEM_OK;
}
IvaliceExmemResult ivalice_exmem_read(const IvaliceExmemState* s,unsigned c,uint32_t a,unsigned n,uint32_t* value) {
    IvaliceExmemResult z=access(s,c,a,n);if(z!=IVALICE_EXMEM_OK)return z;
    if(!value)return IVALICE_EXMEM_INVALID_STATE;
    uintptr_t x=(uintptr_t)s,y=(uintptr_t)value;
    if(x>UINTPTR_MAX-sizeof(*s) || y>UINTPTR_MAX-sizeof(*value) ||
       (x<y+sizeof(*value) && y<x+sizeof(*s)))return IVALICE_EXMEM_INVALID_STATE;
    *value=s->shared|s->local_timing[c];return IVALICE_EXMEM_OK;
}
IvaliceExmemResult ivalice_exmem_write(IvaliceExmemState* s,unsigned c,uint32_t a,unsigned n,uint32_t value) {
    IvaliceExmemResult z=access(s,c,a,n);if(z!=IVALICE_EXMEM_OK)return z;
    if(c!=0 || value>UINT32_C(0xffff) || value&RESERVED ||
       ((value^(s->shared|s->local_timing[0]))&~OWNERS))return IVALICE_EXMEM_UNSUPPORTED;
    s->shared=(s->shared&~OWNERS)|(value&OWNERS);return IVALICE_EXMEM_OK;
}
