/* Native-mode NitroSDK MI copy/fill routines; see dev_native_mi.h. Original
 * code. The words below are ARM assembler encodings of the instructions in
 * the comments (no game bytes); the runtime compares them with guest memory
 * before every native call. */
#include "dev_native_mi.h"
#include <stdlib.h>
#include <string.h>
static const uint32_t clear16[]={
    0xE3A03000u, /* mov  r3,#0            */
    0xE1530002u, /* L: cmp r3,r2          */
    0xBA000000u, /* blt  +0               */
    0xEA000000u, /* b    +0               */
    0xE18100B3u, /* strh r0,[r1,r3]       */
    0xBA000000u, /* blt  +0               */
    0xEA000000u, /* b    +0               */
    0xE2833002u, /* add  r3,r3,#2         */
    0xBAFFFFF7u, /* blt  L                */
    0xE12FFF1Eu, /* bx   lr               */
};
static const uint32_t copy16[]={
    0xE3A0C000u, /* mov  r12,#0           */
    0xE15C0002u, /* L: cmp r12,r2         */
    0xBA000000u, 0xEA000000u,
    0xE19030BCu, /* ldrh r3,[r0,r12]      */
    0xBA000000u, 0xEA000000u,
    0xE18130BCu, /* strh r3,[r1,r12]      */
    0xBA000000u, 0xEA000000u,
    0xE28CC002u, /* add  r12,r12,#2       */
    0xBAFFFFF4u, /* blt  L                */
    0xE12FFF1Eu, /* bx   lr               */
};
static const uint32_t clear32[]={
    0xE081C002u, /* add  r12,r1,r2        */
    0xE151000Cu, /* L: cmp r1,r12         */
    0xBA000000u, 0xEA000000u,
    0xE8A10001u, /* stmia r1!,{r0}        */
    0xBAFFFFFAu, /* blt  L                */
    0xE12FFF1Eu, /* bx   lr               */
};
static const uint32_t copy32[]={
    0xE081C002u, /* add  r12,r1,r2        */
    0xE151000Cu, /* L: cmp r1,r12         */
    0xBA000000u, 0xEA000000u,
    0xE8B00004u, /* ldmia r0!,{r2}        */
    0xBA000000u, 0xEA000000u,
    0xE8A10004u, /* stmia r1!,{r2}        */
    0xBAFFFFF7u, /* blt  L                */
    0xE12FFF1Eu, /* bx   lr               */
};
static const uint32_t clear_fast[]={
    0xE92D03F0u, /* stmdb sp!,{r4-r9}     */
    0xE0819002u, /* add  r9,r1,r2         */
    0xE1A0C2A2u, /* mov  r12,r2,lsr #5    */
    0xE081C28Cu, /* add  r12,r1,r12,lsl #5 */
    0xE1A02000u, /* mov  r2,r0            */
    0xE1A03002u, /* mov  r3,r2            */
    0xE1A04002u, /* mov  r4,r2            */
    0xE1A05002u, /* mov  r5,r2            */
    0xE1A06002u, /* mov  r6,r2            */
    0xE1A07002u, /* mov  r7,r2            */
    0xE1A08002u, /* mov  r8,r2            */
    0xE151000Cu, /* B: cmp r1,r12         */
    0xBA000000u, 0xEA000000u,
    0xE8A101FDu, /* stmia r1!,{r0,r2-r8}  */
    0xBAFFFFFAu, /* blt  B                */
    0xE1510009u, /* W: cmp r1,r9          */
    0xBA000000u, 0xEA000000u,
    0xE8A10001u, /* stmia r1!,{r0}        */
    0xBAFFFFFAu, /* blt  W                */
    0xE8BD03F0u, /* ldmia sp!,{r4-r9}     */
    0xE12FFF1Eu, /* bx   lr               */
};
static const uint32_t copy_fast[]={
    0xE92D07F0u, /* stmdb sp!,{r4-r10}    */
    0xE081A002u, /* add  r10,r1,r2        */
    0xE1A0C2A2u, /* mov  r12,r2,lsr #5    */
    0xE081C28Cu, /* add  r12,r1,r12,lsl #5 */
    0xE151000Cu, /* B: cmp r1,r12         */
    0xBA000000u, 0xEA000000u,
    0xE8B003FCu, /* ldmia r0!,{r2-r9}     */
    0xBA000000u, 0xEA000000u,
    0xE8A103FCu, /* stmia r1!,{r2-r9}     */
    0xBAFFFFF7u, /* blt  B                */
    0xE151000Au, /* W: cmp r1,r10         */
    0xBA000000u, 0xEA000000u,
    0xE8B00004u, /* ldmia r0!,{r2}        */
    0xBA000000u, 0xEA000000u,
    0xE8A10004u, /* stmia r1!,{r2}        */
    0xBAFFFFF7u, /* blt  W                */
    0xE8BD07F0u, /* ldmia sp!,{r4-r10}    */
    0xE12FFF1Eu, /* bx   lr               */
};
#define ROUTINE(name,entry,code) {name,entry,(unsigned)(sizeof(code)/sizeof(code[0])),code}
const DevNativeMiRoutine dev_native_mi_routines[DEV_NATIVE_MI_ROUTINES]={
    ROUTINE("CpuClear16",0x020093B8u,clear16),
    ROUTINE("CpuCopy16",0x020093E0u,copy16),
    ROUTINE("CpuClear32",0x02009414u,clear32),
    ROUTINE("CpuCopy32",0x02009430u,copy32),
    ROUTINE("CpuClearFast",0x02009458u,clear_fast),
    ROUTINE("CpuCopyFast",0x020094B4u,copy_fast),
};
int dev_native_mi_routine(uint32_t pc){
    for(int i=0;i<DEV_NATIVE_MI_ROUTINES;++i)if(dev_native_mi_routines[i].entry==pc)return i;
    return -1;
}
static int below_limit(uint32_t address,uint32_t bytes){
    return (uint64_t)address+bytes<=DEV_NATIVE_MI_ADDRESS_LIMIT;
}
DevNativeMiCheck dev_native_mi_plan(unsigned routine,const uint32_t r[16],DevNativeMiPlan* plan){
    memset(plan,0,sizeof(*plan));plan->routine=routine;
    if(routine>=DEV_NATIVE_MI_ROUTINES)return DEV_NATIVE_MI_ADDRESS;
    const uint32_t size=r[2],lr=r[14];
    /* Every routine treats size as signed; a negative one is left to the guest. */
    if(size>DEV_NATIVE_MI_MAX_BYTES)return DEV_NATIVE_MI_SIZE;
    if(!(lr&1u) && (lr&2u))return DEV_NATIVE_MI_ADDRESS; /* not a valid ARM return */
    const int halves=routine==DEV_NATIVE_MI_CLEAR16 || routine==DEV_NATIVE_MI_COPY16;
    const int copies=routine==DEV_NATIVE_MI_COPY16 || routine==DEV_NATIVE_MI_COPY32 || routine==DEV_NATIVE_MI_COPY_FAST;
    const int fast=routine==DEV_NATIVE_MI_CLEAR_FAST || routine==DEV_NATIVE_MI_COPY_FAST;
    uint32_t units,bytes,blocks=0,tail=0;
    if(halves){units=(size+1u)/2u;bytes=2u*units;}
    else if(fast){blocks=size>>5;tail=((size&31u)+3u)/4u;units=8u*blocks+tail;bytes=4u*units;}
    else{units=(size+3u)/4u;bytes=4u*units;}
    const uint32_t align=halves?1u:3u;
    if(units && ((r[1]&align) || (copies && (r[0]&align))))return DEV_NATIVE_MI_ALIGN;
    /* r1 (and r0) must stay small positive values for the signed compares. */
    if(!below_limit(r[1],bytes) ||(copies && !below_limit(r[0],bytes)))return DEV_NATIVE_MI_ADDRESS;
    plan->destination=r[1];plan->destination_bytes=bytes;plan->units=units;
    if(copies){plan->source=r[0];plan->source_bytes=bytes;}
    if(fast){
        const uint32_t saved=routine==DEV_NATIVE_MI_CLEAR_FAST?24u:28u,sp=r[13];
        if(sp&3u)return DEV_NATIVE_MI_ALIGN;
        if(sp<saved || sp>DEV_NATIVE_MI_ADDRESS_LIMIT)return DEV_NATIVE_MI_ADDRESS;
        plan->stack=sp-saved;plan->stack_bytes=saved;
    }
    switch(routine){
    case DEV_NATIVE_MI_CLEAR16:plan->guest_instructions=8u+6u*units;break;
    case DEV_NATIVE_MI_COPY16:plan->guest_instructions=10u+8u*units;break;
    case DEV_NATIVE_MI_CLEAR32:plan->guest_instructions=6u+4u*units;break;
    case DEV_NATIVE_MI_COPY32:plan->guest_instructions=8u+6u*units;break;
    case DEV_NATIVE_MI_CLEAR_FAST:plan->guest_instructions=21u+4u*blocks+4u*tail;break;
    default:plan->guest_instructions=18u+6u*blocks+6u*tail;break;
    }
    plan->cost=DEV_NATIVE_MI_CALL_CYCLES+(uint64_t)DEV_NATIVE_MI_UNIT_CYCLES*units;
    return DEV_NATIVE_MI_OK;
}
/* NZCV after "cmp a,b". */
static uint32_t compare(uint32_t a,uint32_t b){
    const uint32_t d=a-b;
    return (d&0x80000000u)|(d==0?0x40000000u:0u)|(a>=b?0x20000000u:0u)|((((a^b)&(a^d))>>31)<<28);
}
static void finish(uint32_t r[16],uint32_t* cpsr,uint32_t flags){
    const uint32_t lr=r[14];
    *cpsr=(*cpsr&0x0fffffffu)|flags;
    if(lr&1u)*cpsr|=0x20u;
    r[15]=lr&~1u;
}
void dev_native_mi_run(const DevNativeMiPlan* plan,uint32_t r[16],uint32_t* cpsr,const DevNativeMiBus* bus){
    void* c=bus->context;const uint32_t size=r[2];
    switch(plan->routine){
    case DEV_NATIVE_MI_CLEAR16:{
        uint32_t i=0;
        for(;i<plan->units;++i)bus->write(c,r[1]+2u*i,r[0]&0xffffu,2);
        r[3]=2u*i;finish(r,cpsr,compare(r[3],size));return;
    }
    case DEV_NATIVE_MI_COPY16:{
        uint32_t i=0;
        for(;i<plan->units;++i){r[3]=bus->read(c,r[0]+2u*i,2)&0xffffu;bus->write(c,r[1]+2u*i,r[3],2);}
        r[12]=2u*i;finish(r,cpsr,compare(r[12],size));return;
    }
    case DEV_NATIVE_MI_CLEAR32:{
        r[12]=r[1]+size;
        for(uint32_t i=0;i<plan->units;++i){bus->write(c,r[1],r[0],4);r[1]+=4u;}
        finish(r,cpsr,compare(r[1],r[12]));return;
    }
    case DEV_NATIVE_MI_COPY32:{
        r[12]=r[1]+size;
        for(uint32_t i=0;i<plan->units;++i){r[2]=bus->read(c,r[0],4);r[0]+=4u;bus->write(c,r[1],r[2],4);r[1]+=4u;}
        finish(r,cpsr,compare(r[1],r[12]));return;
    }
    case DEV_NATIVE_MI_CLEAR_FAST:{
        const uint32_t sp=plan->stack;
        for(unsigned k=0;k<6;++k)bus->write(c,sp+4u*k,r[4+k],4);
        const uint32_t end=r[1]+size;
        r[12]=r[1]+((size>>5)<<5);
        for(unsigned k=2;k<=8;++k)r[k]=r[0];
        while((int32_t)r[1]<(int32_t)r[12]){for(unsigned k=0;k<8;++k)bus->write(c,r[1]+4u*k,r[0],4);r[1]+=32u;}
        while((int32_t)r[1]<(int32_t)end){bus->write(c,r[1],r[0],4);r[1]+=4u;}
        const uint32_t flags=compare(r[1],end);
        for(unsigned k=0;k<6;++k)r[4+k]=bus->read(c,sp+4u*k,4);
        finish(r,cpsr,flags);return;
    }
    default:{ /* DEV_NATIVE_MI_COPY_FAST */
        const uint32_t sp=plan->stack;
        for(unsigned k=0;k<7;++k)bus->write(c,sp+4u*k,r[4+k],4);
        const uint32_t end=r[1]+size;
        r[12]=r[1]+((size>>5)<<5);
        while((int32_t)r[1]<(int32_t)r[12]){
            for(unsigned k=0;k<8;++k)r[2+k]=bus->read(c,r[0]+4u*k,4);
            r[0]+=32u;
            for(unsigned k=0;k<8;++k)bus->write(c,r[1]+4u*k,r[2+k],4);
            r[1]+=32u;
        }
        while((int32_t)r[1]<(int32_t)end){r[2]=bus->read(c,r[0],4);r[0]+=4u;bus->write(c,r[1],r[2],4);r[1]+=4u;}
        const uint32_t flags=compare(r[1],end);
        for(unsigned k=0;k<7;++k)r[4+k]=bus->read(c,sp+4u*k,4);
        finish(r,cpsr,flags);return;
    }
    }
}
static int range_of(const DevNativeMiShadow* s,unsigned k,uint32_t a){return s->data[k] && a-s->base[k]<s->bytes[k];}
static uint32_t shadow_read(void* context,uint32_t a,unsigned n){
    DevNativeMiShadow* s=(DevNativeMiShadow*)context;uint32_t v=0;
    for(unsigned i=0;i<n;++i){
        const uint32_t b=a+i;uint8_t byte=0;int found=0;
        for(unsigned k=0;k<2 && !found;++k)if(range_of(s,k,b) && s->written[k][b-s->base[k]]){byte=s->data[k][b-s->base[k]];found=1;}
        if(!found && !s->peek(s->context,b,&byte)){s->failed=1;byte=0;}
        v|=(uint32_t)byte<<(8*i);
    }
    return v;
}
static void shadow_write(void* context,uint32_t a,uint32_t v,unsigned n){
    DevNativeMiShadow* s=(DevNativeMiShadow*)context;
    for(unsigned i=0;i<n;++i){
        const uint32_t b=a+i;int found=0;
        for(unsigned k=0;k<2;++k)if(range_of(s,k,b)){s->data[k][b-s->base[k]]=(uint8_t)(v>>(8*i));s->written[k][b-s->base[k]]=1;found=1;}
        if(!found)s->failed=1; /* outside the planned ranges: cannot happen for a valid plan */
    }
}
int dev_native_mi_shadow_begin(DevNativeMiShadow* s,const DevNativeMiPlan* plan,void* context,
                               int (*peek)(void* context,uint32_t address,uint8_t* value)){
    memset(s,0,sizeof(*s));s->context=context;s->peek=peek;
    s->base[0]=plan->destination;s->bytes[0]=plan->destination_bytes;
    s->base[1]=plan->stack;s->bytes[1]=plan->stack_bytes;
    for(unsigned k=0;k<2;++k)if(s->bytes[k]){
        s->data[k]=(uint8_t*)calloc(s->bytes[k],1);s->written[k]=(uint8_t*)calloc(s->bytes[k],1);
        if(!s->data[k] || !s->written[k]){dev_native_mi_shadow_end(s);return 0;}
    }
    return 1;
}
DevNativeMiBus dev_native_mi_shadow_bus(DevNativeMiShadow* s){
    DevNativeMiBus bus;bus.context=s;bus.read=shadow_read;bus.write=shadow_write;return bus;
}
int dev_native_mi_shadow_compare(const DevNativeMiShadow* s,uint32_t* address){
    for(unsigned k=0;k<2;++k)for(uint32_t i=0;i<s->bytes[k];++i){
        if(!s->written[k][i])continue;
        uint8_t now=0;
        if(!s->peek(s->context,s->base[k]+i,&now) || now!=s->data[k][i]){if(address)*address=s->base[k]+i;return 0;}
    }
    return 1;
}
void dev_native_mi_shadow_end(DevNativeMiShadow* s){
    for(unsigned k=0;k<2;++k){free(s->data[k]);free(s->written[k]);s->data[k]=s->written[k]=NULL;}
}
