/* Native IMA-ADPCM decoder against a hand-written instruction model.
 * Authored data only; no game bytes. The reference side is a small ARM
 * interpreter for exactly the instruction forms of the routine; it executes
 * dev_native_adpcm_code one instruction at a time, with its own flag
 * arithmetic, reading the literal pool and tables from its memory. The native
 * side is dev_native_adpcm_run. For every case both must leave identical memory,
 * R0..R15 and CPSR, the instruction count must equal the plan's, and the shadow
 * overlay must predict the same result without touching memory. */
#include "dev_native_adpcm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native ADPCM check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
#define BASE 0x02018000u
#define MEM 0x10000u
#define RETURN_ARM 0x02FF0000u
#define RETURN_THUMB 0x02FF1001u
static uint8_t original[MEM],reference[MEM],native[MEM];
static uint64_t rng=0x9e3779b97f4a7c15ull;
static uint32_t next(void){rng=rng*6364136223846793005ull+1442695040888963407ull;return (uint32_t)(rng>>32);}
static uint32_t load(const uint8_t* m,uint32_t a,unsigned n){
    CHECK(a>=BASE && a-BASE<=MEM-n);uint32_t v=0;
    for(unsigned i=0;i<n;++i)v|=(uint32_t)m[a-BASE+i]<<(8*i);
    return v;
}
static void store(uint8_t* m,uint32_t a,uint32_t v,unsigned n){
    CHECK(a>=BASE && a-BASE<=MEM-n);
    for(unsigned i=0;i<n;++i)m[a-BASE+i]=(uint8_t)(v>>(8*i));
}
/* ---- reference model ---- */
static int condition(uint32_t cpsr,unsigned cond){
    const unsigned n=(cpsr>>31)&1u,z=(cpsr>>30)&1u,c=(cpsr>>29)&1u,v=(cpsr>>28)&1u;
    switch(cond){
    case 0x0:return z;case 0x1:return !z;case 0x2:return c;case 0x3:return !c;case 0x4:return n;case 0x5:return !n;
    case 0xA:return n==v;case 0xB:return n!=v;case 0xC:return !z && n==v;case 0xD:return z || n!=v;case 0xE:return 1;
    default:CHECK(0);return 0;
    }
}
static uint32_t nz(uint32_t r){return (r&0x80000000u)|(r?0u:1u<<30);}
static uint32_t shifted(uint32_t w,const uint32_t r[16]){
    CHECK(!(w&0x10u)); /* immediate shift amounts only */
    const unsigned type=(w>>5)&3u,amount=(w>>7)&31u;const uint32_t v=r[w&15u];
    switch(type){
    case 0:return v<<amount;
    case 1:CHECK(amount);return v>>amount;
    case 2:CHECK(amount);return (uint32_t)((int32_t)v>>amount);
    default:CHECK(0);return 0;
    }
}
/* Authored timing callbacks (position dependent, not DS values) and the
 * runtime's combine rule (loads/stores overlap up to 6 cycles of code fetch). */
static uint32_t t_code(void* c,uint32_t pc){(void)c;return 1u+((pc>>3)&3u);}
static uint32_t t_mem(void* c,uint32_t a,uint32_t width,uint32_t seq){(void)c;return seq?1u:2u+((a>>4)&1u)+(width==1u);}
static uint32_t t_refill(void* c,uint32_t target){(void)c;return 2u+((target>>2)&1u);}
static uint32_t t_combine(uint32_t code,uint32_t data,uint32_t internal,uint32_t has_data){
    if(has_data){const uint32_t floor_v=code>data?code:data;const uint32_t sum=code+data;const uint32_t over=sum>6u?sum-6u:0u;return over>floor_v?over:floor_v;}
    return internal?code+internal:code;
}
static uint64_t ref_cycles;
static void charge(uint32_t tick){ref_cycles+=tick?tick:1u;}
static unsigned interpret(uint32_t r[16],uint32_t* cpsr,uint8_t* m){
    unsigned count=0;
    r[15]=DEV_NATIVE_ADPCM_ENTRY;
    for(;;){
        const uint32_t pc=r[15];
        if(pc<DEV_NATIVE_ADPCM_ENTRY || pc-DEV_NATIVE_ADPCM_ENTRY>=4u*DEV_NATIVE_ADPCM_WORDS)break; /* returned */
        CHECK(++count<50000000u);
        const uint32_t w=dev_native_adpcm_code[(pc-DEV_NATIVE_ADPCM_ENTRY)/4u],following=pc+4u;
        const uint32_t code=t_code(NULL,pc);
        if(!condition(*cpsr,w>>28)){charge(t_combine(code,0,0,((w>>26)&3u)==1u));r[15]=following;continue;}
        if(((w>>25)&7u)==5u){ /* B */
            CHECK(!((w>>24)&1u));
            const int32_t offset=(int32_t)((w&0x00ffffffu)^0x00800000u)-0x00800000;
            r[15]=pc+8u+(uint32_t)(offset*4);charge(t_refill(NULL,r[15]));continue;
        }
        if(((w>>25)&7u)==4u){ /* LDM/STM */
            const unsigned p=(w>>24)&1u,u=(w>>23)&1u,s=(w>>22)&1u,wb=(w>>21)&1u,l=(w>>20)&1u,rn=(w>>16)&15u,list=w&0xffffu;
            unsigned n=0;for(unsigned i=0;i<16;++i)n+=(list>>i)&1u;
            CHECK(!s && n && !((list>>rn)&1u));
            const uint32_t base=r[rn];
            uint32_t a=u?(p?base+4u:base):(p?base-4u*n:base-4u*n+4u);
            CHECK(!(a&3u));
            uint32_t loaded_pc=0,data=0;int has_pc=0;unsigned seq=0;
            for(unsigned i=0;i<16;++i)if((list>>i)&1u){
                data+=t_mem(NULL,a,4,seq);seq=1;
                if(l){const uint32_t v=load(m,a,4);if(i==15){loaded_pc=v;has_pc=1;}else r[i]=v;}
                else{CHECK(i!=15);store(m,a,r[i],4);}
                a+=4u;
            }
            charge(t_combine(code,data,0,1)+(has_pc?t_refill(NULL,loaded_pc):0u));
            if(wb)r[rn]=u?base+4u*n:base-4u*n;
            if(has_pc){ /* ARMv5: bit 0 selects Thumb */
                if(loaded_pc&1u){*cpsr|=0x20u;r[15]=loaded_pc&~1u;}else{*cpsr&=~0x20u;r[15]=loaded_pc&~3u;}
            }else r[15]=following;
            continue;
        }
        if(((w>>26)&3u)==1u){ /* LDR/LDRB */
            const unsigned reg=(w>>25)&1u,p=(w>>24)&1u,u=(w>>23)&1u,b=(w>>22)&1u,wb=(w>>21)&1u,l=(w>>20)&1u,rn=(w>>16)&15u,rd=(w>>12)&15u;
            CHECK(l && rd!=15u);
            const uint32_t offset=reg?shifted(w,r):(w&0xfffu);
            const uint32_t base=rn==15u?pc+8u:r[rn];
            const uint32_t address=p?(u?base+offset:base-offset):base;
            uint32_t v;
            charge(t_combine(code,t_mem(NULL,address,b?1u:4u,0),0,1));
            if(b)v=load(m,address,1);else{CHECK(!(address&3u));v=load(m,address,4);}
            if(!p){CHECK(!wb);r[rn]=u?base+offset:base-offset;}else CHECK(!wb);
            r[rd]=v;r[15]=following;continue;
        }
        if(((w>>25)&7u)==0u && (w&0x90u)==0x90u && ((w>>5)&3u)==1u){ /* STRH post-index immediate */
            const unsigned p=(w>>24)&1u,u=(w>>23)&1u,imm=(w>>22)&1u,l=(w>>20)&1u,rn=(w>>16)&15u,rd=(w>>12)&15u;
            CHECK(!p && u && imm && !l);
            const uint32_t offset=((w>>4)&0xf0u)|(w&0xfu);
            charge(t_combine(code,t_mem(NULL,r[rn],2,0),0,1));
            CHECK(!(r[rn]&1u));store(m,r[rn],r[rd]&0xffffu,2);r[rn]+=offset;r[15]=following;continue;
        }
        CHECK(((w>>26)&3u)==0u); /* data processing */
        charge(t_combine(code,0,0,0));
        const unsigned imm=(w>>25)&1u,op=(w>>21)&15u,s=(w>>20)&1u,rn=(w>>16)&15u,rd=(w>>12)&15u;
        uint32_t operand;
        if(imm){const unsigned rot=2u*((w>>8)&15u);const uint32_t v=w&0xffu;operand=rot?(v>>rot)|(v<<(32u-rot)):v;CHECK(!rot || !s || op==0xD);}
        else operand=shifted(w,r);
        const uint32_t a=r[rn];
        CHECK(rd!=15u);
        switch(op){
        case 0x0:CHECK(!s);r[rd]=a&operand;break;                       /* AND */
        case 0x2:CHECK(!s);r[rd]=a-operand;break;                       /* SUB */
        case 0x3:CHECK(!s);r[rd]=operand-a;break;                       /* RSB */
        case 0x4:{                                                      /* ADD / ADDS */
            const uint32_t res=a+operand;
            if(s){const int64_t wide=(int64_t)(int32_t)a+(int64_t)(int32_t)operand;
                uint32_t f=nz(res);if((uint64_t)a+(uint64_t)operand>0xffffffffull)f|=1u<<29;if(wide!=(int64_t)(int32_t)res)f|=1u<<28;
                *cpsr=(*cpsr&0x0fffffffu)|f;}
            r[rd]=res;break;}
        case 0x8:{CHECK(s);const uint32_t res=a&operand;*cpsr=(*cpsr&0x3fffffffu)|nz(res);break;} /* TST, small immediate: C kept */
        case 0xA:{CHECK(s);const uint32_t d=a-operand;const int64_t wide=(int64_t)(int32_t)a-(int64_t)(int32_t)operand;   /* CMP */
            uint32_t f=nz(d);if(a>=operand)f|=1u<<29;if(wide!=(int64_t)(int32_t)d)f|=1u<<28;*cpsr=(*cpsr&0x0fffffffu)|f;break;}
        case 0xD:CHECK(!s);r[rd]=operand;break;                         /* MOV */
        default:CHECK(0);
        }
        r[15]=following;
    }
    return count;
}
/* ---- native side ---- */
static uint32_t bus_read(void* c,uint32_t a,unsigned n){return load((uint8_t*)c,a,n);}
static void bus_write(void* c,uint32_t a,uint32_t v,unsigned n){store((uint8_t*)c,a,v,n);}
static int peek(void* c,uint32_t a,uint8_t* v){(void)c;if(a<BASE || a-BASE>=MEM)return 0;*v=native[a-BASE];return 1;}
#define STEP 0x02019000u
#define INDEX 0x02019200u
#define STATE 0x02019300u
#define STACK_TOP 0x0201A000u
#define SOURCE 0x0201C000u
#define DEST 0x02022000u
static unsigned long long samples_done,cases,shadow_cases,exact_cases,refused[DEV_NATIVE_ADPCM_CHECKS];
static void setup(int realistic){
    for(uint32_t i=0;i<MEM;++i)original[i]=(uint8_t)next();
    for(unsigned i=0;i<DEV_NATIVE_ADPCM_WORDS;++i)store(original,DEV_NATIVE_ADPCM_ENTRY+4u*i,dev_native_adpcm_code[i],4);
    store(original,DEV_NATIVE_ADPCM_LITERALS,STEP,4);store(original,DEV_NATIVE_ADPCM_LITERALS+4u,INDEX,4);
    store(original,DEV_NATIVE_ADPCM_LITERALS+8u,realistic?0x007FFF00u:next(),4);
    /* Step table: realistic (growing, scaled by 256) or arbitrary words; index table: small or extreme deltas. */
    uint32_t step=7u<<8;
    for(unsigned i=0;i<=DEV_NATIVE_ADPCM_MAX_INDEX;++i){store(original,STEP+4u*i,realistic?step:next(),4);step+=step/9u+256u;}
    for(unsigned i=0;i<16;++i){
        const int32_t delta=realistic?((i&7u)<4u?-1:(int32_t)(2u*((i&7u)-3u))):(int32_t)(next()%41u)-20;
        store(original,INDEX+4u*i,(uint32_t)(next()%64u?delta:(int32_t)next()),4);
    }
}
static void one(int32_t count,uint32_t src,uint32_t dst,int32_t predictor,uint32_t index,uint32_t lr){
    uint32_t r[16],rn[16],cpsr=0x6000001fu|((next()&0xfu)<<28),ncpsr;
    for(unsigned i=0;i<16;++i)r[i]=next();
    r[0]=src;r[1]=dst;r[2]=(uint32_t)count;r[3]=STATE;r[13]=STACK_TOP-(next()%8u)*4u;r[14]=lr;
    memcpy(reference,original,MEM);
    store(reference,STATE,(uint32_t)predictor,4);store(reference,STATE+4u,index,4);
    memcpy(native,reference,MEM);
    memcpy(rn,r,sizeof(r));ncpsr=cpsr;
    DevNativeAdpcmBus bus={native,bus_read,bus_write};
    DevNativeAdpcmPlan plan;
    const DevNativeAdpcmCheck check=dev_native_adpcm_plan(rn,&bus,&plan);
    if(check!=DEV_NATIVE_ADPCM_OK){++refused[check];return;}
    /* Shadow first: it must not touch memory, then must equal the reference. */
    static uint8_t before[MEM];memcpy(before,native,MEM);
    uint32_t sr0[16];memcpy(sr0,rn,sizeof(sr0));const uint32_t cpsr0=ncpsr;
    DevNativeAdpcmShadow shadow;CHECK(dev_native_adpcm_shadow_begin(&shadow,&plan,NULL,peek));
    uint32_t sr[16];memcpy(sr,rn,sizeof(sr));uint32_t scpsr=ncpsr;
    DevNativeAdpcmBus sbus=dev_native_adpcm_shadow_bus(&shadow);
    dev_native_adpcm_run(&plan,sr,&scpsr,&sbus);
    CHECK(!shadow.failed && !memcmp(before,native,MEM));
    ref_cycles=0;
    const unsigned retired=interpret(r,&cpsr,reference);
    CHECK(retired==plan.guest_instructions);
    /* Exact step from the same start, stopping at random tick bounds and resuming. */
    {
        uint8_t* exact=(uint8_t*)malloc(MEM);CHECK(exact!=NULL);
        memcpy(exact,before,MEM);
        uint32_t er[16];memcpy(er,sr0,sizeof(er));uint32_t ecpsr=cpsr0;
        DevNativeAdpcmBus ebus={exact,bus_read,bus_write};
        const DevNativeAdpcmTiming timing={NULL,t_code,t_mem,t_refill,t_combine};
        uint64_t cyc=1000u;unsigned total=0,calls=0,stop=0;
        er[15]=DEV_NATIVE_ADPCM_ENTRY;
        do{
            const uint64_t bound=next()%4u?(cyc>>1)+1u+next()%200u:~0ull;
            const uint64_t start=cyc;
            const unsigned n=dev_native_adpcm_step(er,&ecpsr,&cyc,bound,&ebus,&timing,&stop);
            CHECK(n>0 && cyc>start);
            if(stop==DEV_NATIVE_ADPCM_STOP_BOUND)CHECK((cyc>>1)>=bound);
            total+=n;++calls;
            CHECK(calls<100000u);
        }while(stop==DEV_NATIVE_ADPCM_STOP_BOUND);
        CHECK(stop==DEV_NATIVE_ADPCM_STOP_EXIT && total==retired && cyc-1000u==ref_cycles);
        for(unsigned i=0;i<16;++i)CHECK(er[i]==r[i]);
        CHECK(ecpsr==cpsr && !memcmp(exact,reference,MEM));
        free(exact);++exact_cases;
    }
    dev_native_adpcm_run(&plan,rn,&ncpsr,&bus);
    CHECK(!memcmp(reference,native,MEM));
    for(unsigned i=0;i<16;++i)CHECK(r[i]==rn[i] && r[i]==sr[i]);
    CHECK(cpsr==ncpsr && cpsr==scpsr);
    uint32_t where=0;CHECK(dev_native_adpcm_shadow_compare(&shadow,&where));
    dev_native_adpcm_shadow_end(&shadow);
    ++cases;++shadow_cases;samples_done+=plan.samples;
}
int main(void){
    for(unsigned round=0;round<240;++round){
        setup(round%3u!=2u);
        for(unsigned k=0;k<40;++k){
            const unsigned pick=next()%10u;
            int32_t count=pick<6?(int32_t)(next()%300u):pick<8?(int32_t)(next()%4000u):pick<9?-(int32_t)(next()%5u):(int32_t)(next()%3u);
            uint32_t src=SOURCE+(next()%64u),dst=DEST+2u*(next()%64u);
            if(next()%8u==0)dst=src&~1u;                         /* destination over the source */
            if(next()%16u==0)dst=STACK_TOP-48u;                   /* destination over the save area and state-free space */
            if(next()%16u==0)dst=STATE-2u*(next()%4u);            /* destination over the state */
            const uint32_t limit=BASE+MEM;
            if((uint64_t)dst+2u*(uint32_t)(count>0?count:0)>limit || (uint64_t)src+(uint32_t)(count>0?count:0)/2u+1u>limit)count=count>0?count%64:count;
            const int32_t predictor=next()%4u?(int32_t)(next()%0x1000000u)-0x800000:(int32_t)next();
            const uint32_t index=next()%16u?next()%89u:next()%120u;
            one(count,src,dst,predictor,index,next()%2u?RETURN_ARM:RETURN_THUMB);
        }
    }
    /* Refusals. */
    setup(1);
    uint32_t r[16]={0};DevNativeAdpcmBus bus={original,bus_read,bus_write};DevNativeAdpcmPlan plan;
    store(original,STATE+4u,10u,4);
    r[0]=SOURCE;r[1]=DEST;r[2]=16u;r[3]=STATE;r[13]=STACK_TOP;
    CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_OK && plan.samples==16u && plan.source_bytes==8u && plan.destination_bytes==32u);
    r[2]=DEV_NATIVE_ADPCM_MAX_SAMPLES+1u;CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_COUNT);r[2]=16u;
    r[1]=DEST+1u;CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_ALIGN);r[1]=DEST;
    r[13]=STACK_TOP+2u;CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_ALIGN);r[13]=STACK_TOP;
    r[3]=STATE+2u;CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_ALIGN);r[3]=STATE;
    store(original,STATE+4u,89u,4);CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_INDEX);
    store(original,STATE+4u,0xffffffffu,4);CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_INDEX);
    store(original,STATE+4u,88u,4);CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_OK);
    r[1]=0x0FFFFFF0u;CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_ADDRESS);r[1]=DEST;
    r[2]=0xFFFFFFFFu;CHECK(dev_native_adpcm_plan(r,&bus,&plan)==DEV_NATIVE_ADPCM_OK && plan.samples==0u && plan.guest_instructions==15u);
    CHECK(cases>5000u && samples_done>1000000u);
    CHECK(exact_cases==cases);
    printf("dev_native_adpcm checks=%llu cases=%llu shadow=%llu exact=%llu samples=%llu refused=count:%llu,align:%llu,index:%llu,address:%llu\n",
        checks,cases,shadow_cases,exact_cases,samples_done,refused[DEV_NATIVE_ADPCM_COUNT],refused[DEV_NATIVE_ADPCM_ALIGN],
        refused[DEV_NATIVE_ADPCM_INDEX],refused[DEV_NATIVE_ADPCM_ADDRESS]);
    return 0;
}
