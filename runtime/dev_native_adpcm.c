/* Native IMA-ADPCM block decoder (see dev_native_adpcm.h). Pure logic: no
 * runtime globals; every guest access goes through the caller's bus. */
#include "dev_native_adpcm.h"
#include <stdlib.h>
#include <string.h>
/* ARM assembler encodings of the routine listed in the header, in order. */
const uint32_t dev_native_adpcm_code[DEV_NATIVE_ADPCM_WORDS]={
    0xE92D4FF8u, /* 080 stmdb sp!,{r3-r11,lr}   */
    0xE59F40BCu, /* 084 ldr r4,[pc,#0xbc]       */
    0xE3A0A000u, /* 088 mov r10,#0              */
    0xE3A0E502u, /* 08c mov lr,#0x800000        */
    0xE8930060u, /* 090 ldmia r3,{r5,r6}        */
    0xE1A0700Au, /* 094 mov r7,r10              */
    0xE7944106u, /* 098 ldr r4,[r4,r6,lsl #2]   */
    0xE59F90A8u, /* 09c ldr r9,[pc,#0xa8]       */
    0xE26EE000u, /* 0a0 rsb lr,lr,#0            */
    0xE59FC0A4u, /* 0a4 ldr r12,[pc,#0xa4]      */
    0xEA000022u, /* 0a8 b 0x138                 */
    0xE35A0000u, /* 0ac cmp r10,#0              */
    0x11A08007u, /* 0b0 movne r8,r7             */
    0x04D07001u, /* 0b4 ldrbeq r7,[r0],#1       */
    0xE2422001u, /* 0b8 sub r2,r2,#1            */
    0x01A08227u, /* 0bc moveq r8,r7,lsr #4      */
    0x0207700Fu, /* 0c0 andeq r7,r7,#15         */
    0xE35A0000u, /* 0c4 cmp r10,#0              */
    0x03A0A001u, /* 0c8 moveq r10,#1            */
    0xE799B108u, /* 0cc ldr r11,[r9,r8,lsl #2] */
    0x13A0A000u, /* 0d0 movne r10,#0            */
    0xE096600Bu, /* 0d4 adds r6,r6,r11          */
    0x43A06000u, /* 0d8 movmi r6,#0             */
    0xE3560058u, /* 0dc cmp r6,#88              */
    0xC3A06058u, /* 0e0 movgt r6,#88            */
    0xE1A0B1C4u, /* 0e4 mov r11,r4,asr #3       */
    0xE3180004u, /* 0e8 tst r8,#4               */
    0x108BB004u, /* 0ec addne r11,r11,r4        */
    0xE3180002u, /* 0f0 tst r8,#2               */
    0x108BB0C4u, /* 0f4 addne r11,r11,r4,asr #1 */
    0xE3180001u, /* 0f8 tst r8,#1               */
    0x108BB144u, /* 0fc addne r11,r11,r4,asr #2 */
    0xE3180008u, /* 100 tst r8,#8               */
    0x1045500Bu, /* 104 subne r5,r5,r11         */
    0x0085500Bu, /* 108 addeq r5,r5,r11         */
    0xE155000Eu, /* 10c cmp r5,lr               */
    0xB1A0500Eu, /* 110 movlt r5,lr             */
    0xE155000Cu, /* 114 cmp r5,r12              */
    0xC1A0500Cu, /* 118 movgt r5,r12            */
    0xE285B080u, /* 11c add r11,r5,#0x80        */
    0xE59F4020u, /* 120 ldr r4,[pc,#0x20]       */
    0xE1A083CBu, /* 124 mov r8,r11,asr #7       */
    0xE08B8C28u, /* 128 add r8,r11,r8,lsr #24   */
    0xE1A08448u, /* 12c mov r8,r8,asr #8        */
    0xE7944106u, /* 130 ldr r4,[r4,r6,lsl #2]   */
    0xE0C180B2u, /* 134 strh r8,[r1],#2         */
    0xE3520000u, /* 138 cmp r2,#0               */
    0xCAFFFFDAu, /* 13c bgt 0x0ac               */
    0xE8830060u, /* 140 stmia r3,{r5,r6}        */
    0xE8BD8FF8u, /* 144 ldmia sp!,{r3-r11,pc}   */
};
static int fits(uint32_t address,uint64_t bytes){return (uint64_t)address+bytes<=DEV_NATIVE_ADPCM_ADDRESS_LIMIT;}
DevNativeAdpcmCheck dev_native_adpcm_plan(const uint32_t r[16],const DevNativeAdpcmBus* bus,DevNativeAdpcmPlan* plan){
    memset(plan,0,sizeof(*plan));
    const int32_t count=(int32_t)r[2];
    const uint32_t samples=count>0?(uint32_t)count:0u;
    if(samples>DEV_NATIVE_ADPCM_MAX_SAMPLES)return DEV_NATIVE_ADPCM_COUNT;
    const uint32_t sp=r[13],state=r[3];
    if((sp&3u) || (state&3u) || (r[1]&1u))return DEV_NATIVE_ADPCM_ALIGN;
    if(sp<40u || !fits(sp-40u,40u) || !fits(state,8u) || !fits(DEV_NATIVE_ADPCM_LITERALS,12u))return DEV_NATIVE_ADPCM_ADDRESS;
    plan->step_table=bus->read(bus->context,DEV_NATIVE_ADPCM_LITERALS,4);
    plan->index_table=bus->read(bus->context,DEV_NATIVE_ADPCM_LITERALS+4u,4);
    if((plan->step_table&3u) || (plan->index_table&3u))return DEV_NATIVE_ADPCM_ALIGN;
    const uint32_t index=bus->read(bus->context,state+4u,4);
    if(index>DEV_NATIVE_ADPCM_MAX_INDEX)return DEV_NATIVE_ADPCM_INDEX;
    plan->samples=samples;plan->source=r[0];plan->source_bytes=(samples+1u)/2u;
    plan->destination=r[1];plan->destination_bytes=2u*samples;
    plan->stack=sp-40u;plan->state=state;
    if(!fits(plan->source,plan->source_bytes) || !fits(plan->destination,plan->destination_bytes) ||
       !fits(plan->step_table,4u*(DEV_NATIVE_ADPCM_MAX_INDEX+1u)) || !fits(plan->index_table,64u))
        return DEV_NATIVE_ADPCM_ADDRESS;
    /* 11 prologue + 2 (first test) + 37 per sample (35 body + test) + 2 epilogue. */
    plan->guest_instructions=15u+37u*samples;
    plan->cost=DEV_NATIVE_ADPCM_CALL_CYCLES+(uint64_t)DEV_NATIVE_ADPCM_SAMPLE_CYCLES*samples;
    return DEV_NATIVE_ADPCM_OK;
}
void dev_native_adpcm_run(const DevNativeAdpcmPlan* plan,uint32_t r[16],uint32_t* cpsr,const DevNativeAdpcmBus* bus){
    void* c=bus->context;
    /* stmdb sp!,{r3-r11,lr} */
    uint32_t sp=r[13]-40u;
    for(unsigned i=0;i<9;++i)bus->write(c,sp+4u*i,r[3+i],4);
    bus->write(c,sp+36u,r[14],4);
    uint32_t r0=r[0],r1=r[1],r2=r[2],r3=r[3];
    uint32_t r4=bus->read(c,DEV_NATIVE_ADPCM_LITERALS,4);           /* ldr r4,=step_table */
    uint32_t r10=0,lr=0x800000u;
    uint32_t r5=bus->read(c,r3,4),r6=bus->read(c,r3+4u,4);         /* ldmia r3,{r5,r6} */
    uint32_t r7=r10,r8=0,r11=0;
    r4=bus->read(c,r4+(r6<<2),4);                                   /* ldr r4,[r4,r6,lsl #2] */
    const uint32_t r9=bus->read(c,DEV_NATIVE_ADPCM_LITERALS+4u,4);  /* ldr r9,=index_table */
    lr=0u-lr;                                                       /* rsb lr,lr,#0 */
    const uint32_t r12=bus->read(c,DEV_NATIVE_ADPCM_LITERALS+8u,4); /* ldr r12,=clamp_high */
    while((int32_t)r2>0){
        const int first=r10==0;
        if(!first)r8=r7;
        else{r7=bus->read(c,r0,1);r0+=1u;}
        r2-=1u;
        if(first){r8=r7>>4;r7&=15u;}
        if(first)r10=1u;
        r11=bus->read(c,r9+(r8<<2),4);
        if(!first)r10=0u;
        r6+=r11;
        if((int32_t)r6<0)r6=0u;                                     /* adds ; movmi */
        if((int32_t)r6>88)r6=88u;
        r11=(uint32_t)((int32_t)r4>>3);
        if(r8&4u)r11+=r4;
        if(r8&2u)r11+=(uint32_t)((int32_t)r4>>1);
        if(r8&1u)r11+=(uint32_t)((int32_t)r4>>2);
        if(r8&8u)r5-=r11;else r5+=r11;
        if((int32_t)r5<(int32_t)lr)r5=lr;
        if((int32_t)r5>(int32_t)r12)r5=r12;
        r11=r5+0x80u;
        r4=bus->read(c,DEV_NATIVE_ADPCM_LITERALS,4);
        r8=(uint32_t)((int32_t)r11>>7);
        r8=r11+(r8>>24);
        r8=(uint32_t)((int32_t)r8>>8);
        r4=bus->read(c,r4+(r6<<2),4);
        bus->write(c,r1,r8&0xffffu,2);r1+=2u;
    }
    /* Flags of the final cmp r2,#0: N, Z; C=1 (no borrow); V=0. */
    uint32_t flags=1u<<29;
    if(r2&0x80000000u)flags|=1u<<31;
    if(!r2)flags|=1u<<30;
    *cpsr=(*cpsr&0x0fffffffu)|flags;
    bus->write(c,r3,r5,4);bus->write(c,r3+4u,r6,4);                /* stmia r3,{r5,r6} */
    for(unsigned i=0;i<9;++i)r[3+i]=bus->read(c,sp+4u*i,4);         /* ldmia sp!,{r3-r11,pc} */
    const uint32_t pc=bus->read(c,sp+36u,4);
    r[0]=r0;r[1]=r1;r[2]=r2;r[12]=r12;r[13]=sp+40u;r[14]=lr;
    if(pc&1u){*cpsr|=0x20u;r[15]=pc&~1u;}else{*cpsr&=~0x20u;r[15]=pc&~3u;}
    (void)plan;
}
/* ---- exact-timing step ---- */
static uint32_t flags_sub(uint32_t a,uint32_t b){
    const uint32_t d=a-b;uint32_t f=(d&0x80000000u)|(d?0u:1u<<30);
    if(a>=b)f|=1u<<29;
    if(((a^b)&(a^d))&0x80000000u)f|=1u<<28;
    return f;
}
static uint32_t flags_add(uint32_t a,uint32_t b){
    const uint32_t s=a+b;uint32_t f=(s&0x80000000u)|(s?0u:1u<<30);
    if(s<a)f|=1u<<29;
    if((~(a^b)&(a^s))&0x80000000u)f|=1u<<28;
    return f;
}
static int cond(uint32_t cpsr,unsigned c){
    const unsigned n=(cpsr>>31)&1u,z=(cpsr>>30)&1u,v=(cpsr>>28)&1u;
    switch(c){case 0x0:return z;case 0x1:return !z;case 0x4:return n;case 0xB:return n!=v;case 0xC:return !z && n==v;default:return 1;}
}
unsigned dev_native_adpcm_step(uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t tick_bound,
                               const DevNativeAdpcmBus* bus,const DevNativeAdpcmTiming* t,unsigned* stop){
    void* c=bus->context;void* tc=t->context;
    unsigned executed=0;
    *stop=0;
    for(;;){
        const uint32_t pc=r[15];
        if(pc<DEV_NATIVE_ADPCM_ENTRY || pc-DEV_NATIVE_ADPCM_ENTRY>=4u*DEV_NATIVE_ADPCM_WORDS || (*cpsr&0x20u)){
            *stop=executed?DEV_NATIVE_ADPCM_STOP_EXIT:DEV_NATIVE_ADPCM_STOP_PC;return executed;
        }
        if(executed && ((*cycles)>>1)>=tick_bound){*stop=DEV_NATIVE_ADPCM_STOP_BOUND;return executed;}
        const unsigned i=(pc-DEV_NATIVE_ADPCM_ENTRY)/4u;
        const uint32_t w=dev_native_adpcm_code[i];
        /* Table loads must stay inside their tables (the plan's region check covers only those). */
        if((i==6u || i==44u) && r[6]>DEV_NATIVE_ADPCM_MAX_INDEX){*stop=DEV_NATIVE_ADPCM_STOP_INDEX;return executed;}
        if(i==19u && r[8]>15u){*stop=DEV_NATIVE_ADPCM_STOP_INDEX;return executed;}
        const uint32_t code=t->code(tc,pc);
        uint32_t data=0,tick,next=pc+4u;
        int has_data=0,branch=0;uint32_t target=0;
        const int pass=cond(*cpsr,w>>28);
        uint32_t f=*cpsr;
        switch(i){
        case 0:{ /* stmdb sp!,{r3-r11,lr} */
            has_data=1;const uint32_t base=r[13]-40u;
            for(unsigned k=0;k<10;++k){const uint32_t a=base+4u*k;data+=t->mem(tc,a,4,k?1u:0u);bus->write(c,a,k<9u?r[3+k]:r[14],4);}
            r[13]=base;break;}
        case 1:case 7:case 9:case 40:{ /* ldr rX,[pc,#imm] */
            has_data=1;const uint32_t a=i==7u?DEV_NATIVE_ADPCM_LITERALS+4u:i==9u?DEV_NATIVE_ADPCM_LITERALS+8u:DEV_NATIVE_ADPCM_LITERALS;
            data+=t->mem(tc,a,4,0);const uint32_t v=bus->read(c,a,4);
            r[i==7u?9u:i==9u?12u:4u]=v;break;}
        case 2:r[10]=0;break;
        case 3:r[14]=0x800000u;break;
        case 4:has_data=1;data+=t->mem(tc,r[3],4,0);r[5]=bus->read(c,r[3],4);data+=t->mem(tc,r[3]+4u,4,1);r[6]=bus->read(c,r[3]+4u,4);break;
        case 5:r[7]=r[10];break;
        case 6:case 44:{has_data=1;const uint32_t a=r[4]+(r[6]<<2);data+=t->mem(tc,a,4,0);r[4]=bus->read(c,a,4);break;}
        case 8:r[14]=0u-r[14];break;
        case 10:branch=1;target=0x02020138u;break;
        case 11:case 17:f=(f&0x0fffffffu)|flags_sub(r[10],0);break;
        case 12:if(pass)r[8]=r[7];break;
        case 13:has_data=1;if(pass){data+=t->mem(tc,r[0],1,0);r[7]=bus->read(c,r[0],1);r[0]+=1u;}break;
        case 14:r[2]-=1u;break;
        case 15:if(pass)r[8]=r[7]>>4;break;
        case 16:if(pass)r[7]&=15u;break;
        case 18:if(pass)r[10]=1u;break;
        case 19:{has_data=1;const uint32_t a=r[9]+(r[8]<<2);data+=t->mem(tc,a,4,0);r[11]=bus->read(c,a,4);break;}
        case 20:if(pass)r[10]=0u;break;
        case 21:f=(f&0x0fffffffu)|flags_add(r[6],r[11]);r[6]+=r[11];break;
        case 22:if(pass)r[6]=0u;break;
        case 23:f=(f&0x0fffffffu)|flags_sub(r[6],88u);break;
        case 24:if(pass)r[6]=88u;break;
        case 25:r[11]=(uint32_t)((int32_t)r[4]>>3);break;
        case 26:case 28:case 30:case 32:{
            const uint32_t m=i==26u?4u:i==28u?2u:i==30u?1u:8u;const uint32_t v=r[8]&m;
            f=(f&0x3fffffffu)|(v&0x80000000u)|(v?0u:1u<<30);break;}
        case 27:if(pass)r[11]+=r[4];break;
        case 29:if(pass)r[11]+=(uint32_t)((int32_t)r[4]>>1);break;
        case 31:if(pass)r[11]+=(uint32_t)((int32_t)r[4]>>2);break;
        case 33:if(pass)r[5]-=r[11];break;
        case 34:if(pass)r[5]+=r[11];break;
        case 35:f=(f&0x0fffffffu)|flags_sub(r[5],r[14]);break;
        case 36:if(pass)r[5]=r[14];break;
        case 37:f=(f&0x0fffffffu)|flags_sub(r[5],r[12]);break;
        case 38:if(pass)r[5]=r[12];break;
        case 39:r[11]=r[5]+0x80u;break;
        case 41:r[8]=(uint32_t)((int32_t)r[11]>>7);break;
        case 42:r[8]=r[11]+(r[8]>>24);break;
        case 43:r[8]=(uint32_t)((int32_t)r[8]>>8);break;
        case 45:has_data=1;data+=t->mem(tc,r[1],2,0);bus->write(c,r[1]&~1u,r[8]&0xffffu,2);r[1]+=2u;break;
        case 46:f=(f&0x0fffffffu)|flags_sub(r[2],0);break;
        case 47:if(pass){branch=1;target=0x020200ACu;}break;
        case 48:has_data=1;data+=t->mem(tc,r[3],4,0);bus->write(c,r[3],r[5],4);data+=t->mem(tc,r[3]+4u,4,1);bus->write(c,r[3]+4u,r[6],4);break;
        case 49:{ /* ldmia sp!,{r3-r11,pc} */
            has_data=1;const uint32_t base=r[13];uint32_t v[10];
            for(unsigned k=0;k<10;++k){const uint32_t a=base+4u*k;data+=t->mem(tc,a,4,k?1u:0u);v[k]=bus->read(c,a,4);}
            for(unsigned k=0;k<9;++k)r[3+k]=v[k];
            r[13]=base+40u;
            tick=t->combine(code,data,0,1)+t->refill(tc,v[9]);
            if(v[9]&1u){f|=0x20u;next=v[9]&~1u;}else{f&=~0x20u;next=v[9]&~3u;}
            *cpsr=f;r[15]=next;++executed;*cycles+=tick?tick:1u;
            continue;}
        default:*stop=DEV_NATIVE_ADPCM_STOP_PC;return executed;
        }
        if(branch){tick=t->refill(tc,target);next=target;}
        else tick=t->combine(code,data,0,has_data?1u:0u);
        *cpsr=f;r[15]=next;++executed;*cycles+=tick?tick:1u;
    }
}
/* ---- shadow overlay ---- */
static int slot(const DevNativeAdpcmShadow* s,uint32_t a,unsigned* which,uint32_t* at){
    for(unsigned i=0;i<3;++i)if(s->bytes[i] && a>=s->base[i] && a-s->base[i]<s->bytes[i]){*which=i;*at=a-s->base[i];return 1;}
    return 0;
}
static uint32_t shadow_read(void* context,uint32_t a,unsigned n){
    DevNativeAdpcmShadow* s=(DevNativeAdpcmShadow*)context;uint32_t v=0;
    for(unsigned k=0;k<n;++k){
        uint8_t b=0;unsigned w;uint32_t at;
        if(slot(s,a+k,&w,&at) && s->written[w][at])b=s->data[w][at];
        else if(!s->peek(s->context,a+k,&b))s->failed=1;
        v|=(uint32_t)b<<(8*k);
    }
    return v;
}
static void shadow_write(void* context,uint32_t a,uint32_t v,unsigned n){
    DevNativeAdpcmShadow* s=(DevNativeAdpcmShadow*)context;
    for(unsigned k=0;k<n;++k){unsigned w;uint32_t at;
        if(slot(s,a+k,&w,&at)){s->data[w][at]=(uint8_t)(v>>(8*k));s->written[w][at]=1;}else s->failed=1;}
}
int dev_native_adpcm_shadow_begin(DevNativeAdpcmShadow* s,const DevNativeAdpcmPlan* plan,void* context,
                                  int (*peek)(void* context,uint32_t address,uint8_t* value)){
    memset(s,0,sizeof(*s));s->context=context;s->peek=peek;
    s->base[0]=plan->stack;s->bytes[0]=40u;
    s->base[1]=plan->state;s->bytes[1]=8u;
    s->base[2]=plan->destination;s->bytes[2]=plan->destination_bytes;
    for(unsigned i=0;i<3;++i)if(s->bytes[i]){
        s->data[i]=(uint8_t*)calloc(s->bytes[i],1);s->written[i]=(uint8_t*)calloc(s->bytes[i],1);
        if(!s->data[i] || !s->written[i]){dev_native_adpcm_shadow_end(s);return 0;}
    }
    return 1;
}
DevNativeAdpcmBus dev_native_adpcm_shadow_bus(DevNativeAdpcmShadow* s){DevNativeAdpcmBus b={s,shadow_read,shadow_write};return b;}
int dev_native_adpcm_shadow_compare(const DevNativeAdpcmShadow* s,uint32_t* address){
    for(unsigned i=0;i<3;++i)for(uint32_t at=0;at<s->bytes[i];++at){
        if(!s->written[i][at])continue;
        /* Ranges may overlap; the last writer wins, so judge each address by the slot that owns it. */
        unsigned w;uint32_t own;if(!slot(s,s->base[i]+at,&w,&own) || w!=i)continue;
        uint8_t now=0;
        if(!s->peek(s->context,s->base[i]+at,&now) || now!=s->data[i][at]){*address=s->base[i]+at;return 0;}
    }
    return 1;
}
void dev_native_adpcm_shadow_end(DevNativeAdpcmShadow* s){
    for(unsigned i=0;i<3;++i){free(s->data[i]);free(s->written[i]);s->data[i]=s->written[i]=NULL;}
}
