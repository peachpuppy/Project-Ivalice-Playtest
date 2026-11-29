/* Native MI copy/fill routines against a hand-written instruction model.
 * Authored data only; no game bytes. The reference side is a tiny ARM
 * interpreter for exactly the instruction forms these loops use; it executes
 * the routine's own code words (dev_native_mi_routines), one instruction at a
 * time, with its own flag arithmetic. The native side is dev_native_mi_run.
 * For every case both must leave identical memory, R0..R15 and CPSR, the
 * guest instruction count must equal the plan's, and the shadow overlay must
 * predict the same result without touching memory. */
#include "dev_native_mi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native MI check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static int fail(int line){fprintf(stderr,"native MI check failed line %d\n",line);exit(1);}
#define BASE 0x02000000u
#define MEM 0x4000u
#define RETURN_ARM 0x02FF0000u
static uint8_t original[MEM],reference[MEM],native[MEM],shadowed[MEM];
static unsigned long long cases[DEV_NATIVE_MI_ROUTINES],rejected[DEV_NATIVE_MI_CHECKS],guest_instructions;
static uint64_t state=0x9e3779b97f4a7c15ull;
static uint32_t next(void){state=state*6364136223846793005ull+1442695040888963407ull;return (uint32_t)(state>>32);}
static uint32_t load(const uint8_t* m,uint32_t a,unsigned n){
    CHECK(a>=BASE && a-BASE<=MEM-n);uint32_t v=0;
    for(unsigned i=0;i<n;++i)v|=(uint32_t)m[a-BASE+i]<<(8*i);
    return v;
}
static void store(uint8_t* m,uint32_t a,uint32_t v,unsigned n){
    CHECK(a>=BASE && a-BASE<=MEM-n);
    for(unsigned i=0;i<n;++i)m[a-BASE+i]=(uint8_t)(v>>(8*i));
}
/* ---- reference: instruction-by-instruction model ---- */
static int condition(uint32_t cpsr,unsigned cond){
    const unsigned n=(cpsr>>31)&1u,z=(cpsr>>30)&1u,c=(cpsr>>29)&1u,v=(cpsr>>28)&1u;
    switch(cond){
    case 0x0:return z;case 0x1:return !z;case 0x2:return c;case 0x3:return !c;
    case 0xA:return n==v;case 0xB:return n!=v;case 0xE:return 1;
    default:return fail(__LINE__);
    }
}
/* CMP flags from 64-bit arithmetic (independent of the module's formula). */
static uint32_t cmp_flags(uint32_t a,uint32_t b){
    const uint32_t d=a-b;
    const int64_t wide=(int64_t)(int32_t)a-(int64_t)(int32_t)b;
    uint32_t f=0;
    if(d&0x80000000u)f|=1u<<31;
    if(d==0)f|=1u<<30;
    if((uint64_t)a>=(uint64_t)b)f|=1u<<29; /* no borrow */
    if(wide!=(int64_t)(int32_t)d)f|=1u<<28;
    return f;
}
static unsigned interpret(const DevNativeMiRoutine* routine,uint32_t r[16],uint32_t* cpsr,uint8_t* m,uint32_t stop){
    unsigned count=0;
    while(r[15]!=stop){
        CHECK(r[15]>=routine->entry && r[15]-routine->entry<4u*routine->words && !(r[15]&3u) && !(*cpsr&0x20u));
        CHECK(++count<10000000u);
        const uint32_t pc=r[15],w=routine->code[(pc-routine->entry)/4u],following=pc+4u;
        if(!condition(*cpsr,w>>28)){r[15]=following;continue;}
        if((w&0x0ffffff0u)==0x012fff10u){ /* BX */
            const uint32_t t=r[w&15u];*cpsr=(t&1u)?*cpsr|0x20u:*cpsr&~0x20u;r[15]=t&~1u;continue;
        }
        if(((w>>25)&7u)==5u){ /* B */
            CHECK(!((w>>24)&1u));
            const int32_t offset=(int32_t)((w&0x00ffffffu)^0x00800000u)-0x00800000;
            r[15]=pc+8u+(uint32_t)(offset*4);continue;
        }
        if(((w>>25)&7u)==4u){ /* LDM/STM */
            const unsigned p=(w>>24)&1u,u=(w>>23)&1u,s=(w>>22)&1u,wb=(w>>21)&1u,l=(w>>20)&1u,rn=(w>>16)&15u,list=w&0xffffu;
            unsigned n=0;for(unsigned i=0;i<16;++i)n+=(list>>i)&1u;
            CHECK(!s && n && !((list>>rn)&1u) && !((list>>15)&1u));
            const uint32_t base=r[rn];
            uint32_t a=u?(p?base+4u:base):(p?base-4u*n:base-4u*n+4u);
            CHECK(!(a&3u));
            for(unsigned i=0;i<16;++i)if((list>>i)&1u){if(l)r[i]=load(m,a,4);else store(m,a,r[i],4);a+=4u;}
            if(wb)r[rn]=u?base+4u*n:base-4u*n;
            r[15]=following;continue;
        }
        if(((w>>25)&7u)==0u && (w&0x90u)==0x90u && ((w>>5)&3u)==1u){ /* LDRH/STRH */
            const unsigned p=(w>>24)&1u,u=(w>>23)&1u,imm=(w>>22)&1u,wb=(w>>21)&1u,l=(w>>20)&1u,rn=(w>>16)&15u,rd=(w>>12)&15u;
            CHECK(p && !wb && rd!=15u);
            const uint32_t offset=imm?(((w>>4)&0xf0u)|(w&0xfu)):r[w&15u];
            const uint32_t a=u?r[rn]+offset:r[rn]-offset;
            CHECK(!(a&1u));
            if(l)r[rd]=load(m,a,2);else store(m,a,r[rd]&0xffffu,2);
            r[15]=following;continue;
        }
        CHECK(((w>>26)&3u)==0u); /* data processing: MOV, ADD, CMP */
        const unsigned imm=(w>>25)&1u,op=(w>>21)&15u,s=(w>>20)&1u,rn=(w>>16)&15u,rd=(w>>12)&15u;
        uint32_t operand;
        if(imm){const unsigned rot=2u*((w>>8)&15u);const uint32_t v=w&0xffu;operand=rot?(v>>rot)|(v<<(32u-rot)):v;}
        else{
            CHECK(!(w&0x10u));
            const unsigned type=(w>>5)&3u,amount=(w>>7)&31u;const uint32_t v=r[w&15u];
            if(type==0)operand=v<<amount;else{CHECK(type==1u && amount);operand=v>>amount;}
        }
        if(op==0xDu){CHECK(!s && rd!=15u);r[rd]=operand;}
        else if(op==0x4u){CHECK(!s && rd!=15u);r[rd]=r[rn]+operand;}
        else{CHECK(op==0xAu && s);*cpsr=(*cpsr&0x0fffffffu)|cmp_flags(r[rn],operand);}
        r[15]=following;
    }
    return count;
}
/* ---- native side ---- */
typedef struct Bus {uint8_t* m;const DevNativeMiPlan* plan;} Bus;
static int inside(uint32_t a,unsigned n,uint32_t base,uint32_t bytes){return a>=base && (uint64_t)a+n<=(uint64_t)base+bytes;}
static uint32_t bus_read(void* c,uint32_t a,unsigned n){
    const Bus* b=(const Bus*)c;
    CHECK(inside(a,n,b->plan->source,b->plan->source_bytes) || inside(a,n,b->plan->stack,b->plan->stack_bytes));
    return load(b->m,a,n);
}
static void bus_write(void* c,uint32_t a,uint32_t v,unsigned n){
    const Bus* b=(const Bus*)c;
    CHECK(inside(a,n,b->plan->destination,b->plan->destination_bytes) || inside(a,n,b->plan->stack,b->plan->stack_bytes));
    store(b->m,a,v,n);
}
static int peek(void* c,uint32_t a,uint8_t* v){
    const uint8_t* m=(const uint8_t*)c;
    if(a<BASE || a-BASE>=MEM)return 0;
    *v=m[a-BASE];return 1;
}
static DevNativeMiCheck one(unsigned routine,uint32_t r0,uint32_t r1,uint32_t r2,uint32_t sp,uint32_t lr){
    const DevNativeMiRoutine* info=&dev_native_mi_routines[routine];
    for(unsigned i=0;i<MEM;i+=4)store(original,BASE+i,next(),4);
    uint32_t entry[16];
    for(unsigned i=0;i<16;++i)entry[i]=next();
    entry[0]=r0;entry[1]=r1;entry[2]=r2;entry[13]=sp;entry[14]=lr;entry[15]=info->entry;
    const uint32_t entry_cpsr=(next()&0xf0000000u)|0x1fu;
    DevNativeMiPlan plan;
    const DevNativeMiCheck check=dev_native_mi_plan(routine,entry,&plan);
    if(check!=DEV_NATIVE_MI_OK){++rejected[check];return check;}
    ++cases[routine];
    /* Reference. */
    uint32_t want[16],want_cpsr=entry_cpsr;memcpy(want,entry,sizeof(want));memcpy(reference,original,MEM);
    const unsigned count=interpret(info,want,&want_cpsr,reference,lr&~1u);
    CHECK(count==plan.guest_instructions);guest_instructions+=count;
    CHECK(plan.cost==DEV_NATIVE_MI_CALL_CYCLES+(uint64_t)DEV_NATIVE_MI_UNIT_CYCLES*plan.units);
    /* Native. */
    uint32_t got[16],got_cpsr=entry_cpsr;memcpy(got,entry,sizeof(got));memcpy(native,original,MEM);
    Bus b;b.m=native;b.plan=&plan;
    DevNativeMiBus bus;bus.context=&b;bus.read=bus_read;bus.write=bus_write;
    dev_native_mi_run(&plan,got,&got_cpsr,&bus);
    CHECK(!memcmp(native,reference,MEM));
    for(unsigned i=0;i<16;++i)if(got[i]!=want[i]){fprintf(stderr,"%s size=%u r%u native=%08x reference=%08x\n",info->name,r2,i,got[i],want[i]);fail(__LINE__);}
    CHECK(got_cpsr==want_cpsr);
    /* Every byte outside the planned destination and stack ranges is untouched. */
    for(uint32_t i=0;i<MEM;++i)if(reference[i]!=original[i])
        CHECK(inside(BASE+i,1,plan.destination,plan.destination_bytes) || inside(BASE+i,1,plan.stack,plan.stack_bytes));
    /* Shadow: predicts from untouched memory, changes nothing, then compares. */
    memcpy(shadowed,original,MEM);
    DevNativeMiShadow shadow;CHECK(dev_native_mi_shadow_begin(&shadow,&plan,shadowed,peek));
    uint32_t predicted[16],predicted_cpsr=entry_cpsr;memcpy(predicted,entry,sizeof(predicted));
    DevNativeMiBus overlay=dev_native_mi_shadow_bus(&shadow);
    dev_native_mi_run(&plan,predicted,&predicted_cpsr,&overlay);
    CHECK(!shadow.failed && !memcmp(shadowed,original,MEM));
    CHECK(!memcmp(predicted,want,sizeof(want)) && predicted_cpsr==want_cpsr);
    memcpy(shadowed,reference,MEM);
    uint32_t where=0;CHECK(dev_native_mi_shadow_compare(&shadow,&where));
    if(plan.destination_bytes){
        const uint32_t at=plan.destination+(next()%plan.destination_bytes);
        shadowed[at-BASE]^=0x5au;CHECK(!dev_native_mi_shadow_compare(&shadow,&where) && where==at);
    }
    dev_native_mi_shadow_end(&shadow);
    return check;
}
int main(void){
    /* Code words: each routine starts at its entry and ends with BX LR. */
    for(unsigned i=0;i<DEV_NATIVE_MI_ROUTINES;++i){
        const DevNativeMiRoutine* r=&dev_native_mi_routines[i];
        CHECK(dev_native_mi_routine(r->entry)==(int)i && r->code[r->words-1]==0xE12FFF1Eu);
    }
    CHECK(dev_native_mi_routine(0x020093BCu)==-1 && dev_native_mi_routine(0x02009650u)==-1);
    static const uint32_t big[]={255,256,257,510,511,512,513,1000,1023,1024,1025,2047,2048,2049,4095,4096,4097};
    const uint32_t stack_top=BASE+MEM-0x100u;
    for(unsigned routine=0;routine<DEV_NATIVE_MI_ROUTINES;++routine){
        const int halves=routine<=(unsigned)DEV_NATIVE_MI_COPY16;
        const int copies=routine==DEV_NATIVE_MI_COPY16 || routine==DEV_NATIVE_MI_COPY32 || routine==DEV_NATIVE_MI_COPY_FAST;
        const int fast=routine>=(unsigned)DEV_NATIVE_MI_CLEAR_FAST;
        const uint32_t step=halves?2u:4u;
        for(uint32_t pass=0;pass<200u+(uint32_t)(sizeof(big)/sizeof(big[0]));++pass){
            const uint32_t size=pass<200u?pass:big[pass-200u];
            /* Separate ranges, several alignments, both return modes. */
            for(uint32_t shift=0;shift<3;++shift){
                const uint32_t src=BASE+0x0100u+shift*step,dst=BASE+0x1400u+shift*step*3u;
                for(uint32_t lr=RETURN_ARM;lr<=RETURN_ARM+1u;++lr)
                    CHECK(one(routine,copies?src:next(),dst,size,stack_top,lr)==DEV_NATIVE_MI_OK);
            }
            /* Overlapping copies in both directions (forward copy semantics). */
            if(copies && size<=1100u){
                static const int32_t deltas[]={-64,-36,-32,-8,-4,-2,0,2,4,8,32,36,64};
                for(unsigned d=0;d<sizeof(deltas)/sizeof(deltas[0]);++d){
                    if((uint32_t)(deltas[d]<0?-deltas[d]:deltas[d])%step)continue;
                    const uint32_t src=BASE+0x1800u;
                    CHECK(one(routine,src,src+(uint32_t)deltas[d],size,stack_top,RETURN_ARM)==DEV_NATIVE_MI_OK);
                }
            }
            /* Fast routines: the register save area inside the destination. */
            if(fast && size>=64u && size<=1100u){
                const uint32_t dst=BASE+0x2000u;
                CHECK(one(routine,copies?BASE+0x0100u:next(),dst,size,dst+32u,RETURN_ARM)==DEV_NATIVE_MI_OK);
                CHECK(one(routine,copies?dst+4u:next(),dst,size,dst+((size-4u)&~3u),RETURN_ARM+1u)==DEV_NATIVE_MI_OK);
            }
            /* Misaligned accesses are left to the guest whenever anything is stored. */
            if(size){
                CHECK(one(routine,copies?BASE+0x0100u:next(),BASE+0x1401u,size,stack_top,RETURN_ARM)==DEV_NATIVE_MI_ALIGN);
                if(copies)CHECK(one(routine,BASE+0x0101u,BASE+0x1400u,size,stack_top,RETURN_ARM)==DEV_NATIVE_MI_ALIGN);
                if(!halves)CHECK(one(routine,copies?BASE+0x0102u:next(),BASE+0x1402u,size,stack_top,RETURN_ARM)==DEV_NATIVE_MI_ALIGN);
            }
        }
        /* Refusals: negative or oversized sizes, bad LR, addresses near the limit, bad SP. */
        CHECK(one(routine,BASE+0x100u,BASE+0x1400u,0xfffffffeu,stack_top,RETURN_ARM)==DEV_NATIVE_MI_SIZE);
        CHECK(one(routine,BASE+0x100u,BASE+0x1400u,0x80000000u,stack_top,RETURN_ARM)==DEV_NATIVE_MI_SIZE);
        CHECK(one(routine,BASE+0x100u,BASE+0x1400u,DEV_NATIVE_MI_MAX_BYTES+1u,stack_top,RETURN_ARM)==DEV_NATIVE_MI_SIZE);
        CHECK(one(routine,BASE+0x100u,BASE+0x1400u,8,stack_top,RETURN_ARM+2u)==DEV_NATIVE_MI_ADDRESS);
        CHECK(one(routine,BASE+0x100u,DEV_NATIVE_MI_ADDRESS_LIMIT-4u,8,stack_top,RETURN_ARM)==DEV_NATIVE_MI_ADDRESS);
        if(copies)CHECK(one(routine,0xfffffff0u,BASE+0x1400u,8,stack_top,RETURN_ARM)==DEV_NATIVE_MI_ADDRESS);
        if(fast){
            CHECK(one(routine,BASE+0x100u,BASE+0x1400u,8,stack_top+2u,RETURN_ARM)==DEV_NATIVE_MI_ALIGN);
            CHECK(one(routine,BASE+0x100u,BASE+0x1400u,8,8u,RETURN_ARM)==DEV_NATIVE_MI_ADDRESS);
        }
        /* The largest accepted size is planned (not run: the test memory is small). */
        { uint32_t r[16]={0};DevNativeMiPlan plan;r[0]=BASE;r[1]=BASE+0x400000u;r[2]=DEV_NATIVE_MI_MAX_BYTES;r[13]=stack_top;r[14]=RETURN_ARM;
          CHECK(dev_native_mi_plan(routine,r,&plan)==DEV_NATIVE_MI_OK && plan.destination_bytes==DEV_NATIVE_MI_MAX_BYTES); }
    }
    printf("dev_native_mi checks=%llu cases=%llu,%llu,%llu,%llu,%llu,%llu refused=size:%llu,align:%llu,address:%llu guest_instructions=%llu\n",
           checks,cases[0],cases[1],cases[2],cases[3],cases[4],cases[5],rejected[DEV_NATIVE_MI_SIZE],rejected[DEV_NATIVE_MI_ALIGN],
           rejected[DEV_NATIVE_MI_ADDRESS],guest_instructions);
    return 0;
}
