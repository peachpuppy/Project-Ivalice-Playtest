/* Native linear key scans against a hand-written instruction model.
 * Authored data only. The reference executes each scan's own code words from
 * the loop head, one instruction at a time with its own flag arithmetic, until
 * it reaches the loop exit or the found path (the found PC with Z set). The
 * native side is dev_native_scan_run. Both must agree on R0..R15, NZCV and the
 * instruction count. */
#include "dev_native_scan.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native scan check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
#define BASE 0x02100000u
#define MEM 0x20000u
static uint8_t mem[MEM];
static uint64_t rng=0x2545f4914f6cdd1dull;
static uint32_t next(void){rng=rng*6364136223846793005ull+1442695040888963407ull;return (uint32_t)(rng>>32);}
static uint32_t load(uint32_t a,unsigned n){CHECK(a>=BASE && a-BASE<=MEM-n);uint32_t v=0;for(unsigned i=0;i<n;++i)v|=(uint32_t)mem[a-BASE+i]<<(8*i);return v;}
static void store(uint32_t a,uint32_t v,unsigned n){CHECK(a>=BASE && a-BASE<=MEM-n);for(unsigned i=0;i<n;++i)mem[a-BASE+i]=(uint8_t)(v>>(8*i));}
static int condition(uint32_t cpsr,unsigned cond){
    const unsigned n=(cpsr>>31)&1u,z=(cpsr>>30)&1u,v=(cpsr>>28)&1u;
    switch(cond){case 0x0:return z;case 0x1:return !z;case 0xB:return n!=v;case 0xE:return 1;default:CHECK(0);return 0;}
}
static uint32_t cmp_flags(uint32_t a,uint32_t b){
    const uint32_t d=a-b;const int64_t wide=(int64_t)(int32_t)a-(int64_t)(int32_t)b;uint32_t f=0;
    if(d&0x80000000u)f|=1u<<31;if(!d)f|=1u<<30;if((uint64_t)a>=(uint64_t)b)f|=1u<<29;if(wide!=(int64_t)(int32_t)d)f|=1u<<28;
    return f;
}
static uint32_t t_code(void* c,uint32_t pc){(void)c;return 1u+((pc>>3)&3u);}
static uint32_t t_mem(void* c,uint32_t a,uint32_t width,uint32_t seq){(void)c;return seq?1u:2u+((a>>4)&1u)+(width==2u);}
static uint32_t t_refill(void* c,uint32_t target){(void)c;return 2u+((target>>2)&1u);}
static uint32_t t_combine(uint32_t code,uint32_t data,uint32_t internal,uint32_t has_data){
    if(has_data){const uint32_t floor_v=code>data?code:data;const uint32_t sum=code+data;const uint32_t over=sum>6u?sum-6u:0u;return over>floor_v?over:floor_v;}
    return internal?code+internal:code;
}
static uint64_t ref_cycles;
static void charge(uint32_t tick){ref_cycles+=tick?tick:1u;}
static unsigned interpret(const DevNativeScan* s,uint32_t r[16],uint32_t* cpsr){
    unsigned count=0;r[15]=s->head;
    for(;;){
        const uint32_t pc=r[15];
        if(pc==s->end_pc)break;
        if(pc==s->found_pc && ((*cpsr>>30)&1u))break;
        CHECK(pc>=s->head && pc-s->head<4u*s->words && ++count<100000000u);
        const uint32_t w=s->code[(pc-s->head)/4u];const uint32_t code=t_code(NULL,pc);
        if(!condition(*cpsr,w>>28)){charge(t_combine(code,0,0,((w>>25)&7u)==4u));r[15]=pc+4u;continue;}
        if(((w>>25)&7u)==5u){CHECK(!((w>>24)&1u));const int32_t off=(int32_t)((w&0x00ffffffu)^0x00800000u)-0x00800000;r[15]=pc+8u+(uint32_t)(off*4);charge(t_refill(NULL,r[15]));continue;}
        if(((w>>26)&3u)==1u){ /* LDR rd,[rn,#imm] */
            CHECK(!((w>>25)&1u) && ((w>>24)&1u) && ((w>>23)&1u) && !((w>>22)&1u) && !((w>>21)&1u) && ((w>>20)&1u));
            const uint32_t a=r[(w>>16)&15u]+(w&0xfffu);CHECK(!(a&3u));charge(t_combine(code,t_mem(NULL,a,4,0),0,1));r[(w>>12)&15u]=load(a,4);r[15]=pc+4u;continue;
        }
        if(((w>>25)&7u)==0u && (w&0xf0u)==0xb0u){ /* LDRH rd,[rn,#imm] */
            CHECK(((w>>24)&1u) && ((w>>22)&1u) && ((w>>20)&1u) && !((w>>21)&1u));
            const uint32_t a=r[(w>>16)&15u]+(((w>>4)&0xf0u)|(w&0xfu));CHECK(!(a&1u));charge(t_combine(code,t_mem(NULL,a,2,0),0,1));r[(w>>12)&15u]=load(a,2);r[15]=pc+4u;continue;
        }
        CHECK(((w>>26)&3u)==0u);
        charge(t_combine(code,0,0,0));
        const unsigned imm=(w>>25)&1u,op=(w>>21)&15u,rn=(w>>16)&15u,rd=(w>>12)&15u;
        uint32_t operand;
        if(imm){const unsigned rot=2u*((w>>8)&15u);const uint32_t v=w&0xffu;CHECK(!rot);operand=v;}
        else{CHECK(!(w&0xff0u));operand=r[w&15u];}
        if(op==0xAu){CHECK((w>>20)&1u);*cpsr=(*cpsr&0x0fffffffu)|cmp_flags(r[rn],operand);}
        else{CHECK(op==0x4u && !((w>>20)&1u));r[rd]=r[rn]+operand;}
        r[15]=pc+4u;
    }
    return count;
}
static uint32_t bus_read(void* c,uint32_t a,unsigned n){(void)c;return load(a,n);}
static unsigned long long cases[DEV_NATIVE_SCANS],found[DEV_NATIVE_SCANS],entries_seen,exact_cases;
static void one(unsigned scan){
    const DevNativeScan* s=&dev_native_scans[scan];
    uint32_t r[16],n[16],cpsr=0x6000001fu|((next()&0xfu)<<28),ncpsr;
    for(unsigned i=0;i<16;++i)r[i]=next();
    const unsigned count=next()%5u?next()%700u+1u:next()%5000u+1u;
    const uint32_t table=BASE+s->width*((next()%64u));
    CHECK(table+(uint64_t)count*s->stride<=BASE+MEM);
    const uint32_t start=next()%3u?0u:next()%count;
    r[s->pointer]=table+start*s->stride;r[s->counter]=next()%8u?start:(uint32_t)((int32_t)start-(int32_t)(next()%3u));
    r[s->limit]=table?count:count;
    if(next()%32u==0)r[s->limit]=r[s->counter]-(next()%3u); /* head reached with counter >= limit: one body runs */
    /* Fill entries: mostly other values, some zeros, the key at a random place or nowhere. */
    const uint32_t key=s->width==2?1u+next()%0xfffeu:next();
    for(unsigned i=0;i<count+1u && table+i*s->stride+s->width<=BASE+MEM;++i){
        uint32_t v=s->width==2?next()&0xffffu:next();
        if(next()%6u==0)v=0;
        if(v==key)v^=1u;
        store(table+i*s->stride,v,s->width);
    }
    if(next()%3u){const unsigned at=next()%count;store(table+at*s->stride,key,s->width);}
    if(s->width==2 && next()%5u==0)r[s->key]=key|0x10000u; /* never equal: a 16-bit load is zero-extended */
    else r[s->key]=key;
    memcpy(n,r,sizeof(r));ncpsr=cpsr;
    DevNativeScanPlan plan;
    if(dev_native_scan_plan(scan,n,&plan)!=DEV_NATIVE_SCAN_OK)return;
    uint32_t e[16];memcpy(e,n,sizeof(e));e[15]=s->head;uint32_t ecpsr=ncpsr;
    ref_cycles=0;
    const unsigned retired=interpret(s,r,&cpsr);
    const DevNativeScanBus bus={NULL,bus_read};
    const DevNativeScanResult res=dev_native_scan_run(&plan,n,&ncpsr,&bus);
    for(unsigned i=0;i<16;++i)CHECK(r[i]==n[i]);
    CHECK(cpsr==ncpsr && retired==res.guest_instructions && res.iterations<=plan.entries);
    CHECK(res.found==(unsigned)(r[15]==s->found_pc));
    {   /* exact step with random bounds, resumed until the found path or the loop exit */
        const DevNativeScanTiming timing={NULL,t_code,t_mem,t_refill,t_combine};
        uint64_t cyc=500u;unsigned total=0,stop=0,calls=0;
        do{const uint64_t bound=next()%3u?(cyc>>1)+1u+next()%40u:~0ull;const uint64_t before=cyc;
            const unsigned k=dev_native_scan_step(scan,e,&ecpsr,&cyc,bound,&bus,&timing,&stop);
            CHECK(k>0 && cyc>before);if(stop==DEV_NATIVE_SCAN_STOP_BOUND)CHECK((cyc>>1)>=bound);total+=k;CHECK(++calls<10000000u);
        }while(stop==DEV_NATIVE_SCAN_STOP_BOUND);
        CHECK(stop==(res.found?(unsigned)DEV_NATIVE_SCAN_STOP_FOUND:(unsigned)DEV_NATIVE_SCAN_STOP_END));
        for(unsigned i=0;i<16;++i)CHECK(e[i]==r[i]);
        CHECK(ecpsr==cpsr && total==retired && cyc-500u==ref_cycles);++exact_cases;
    }
    ++cases[scan];found[scan]+=res.found;entries_seen+=res.iterations;
}
int main(void){
    for(unsigned i=0;i<MEM;++i)mem[i]=(uint8_t)next();
    for(unsigned k=0;k<60000;++k)one(k%DEV_NATIVE_SCANS);
    CHECK(dev_native_scan_at(0x020F14E4u)==DEV_NATIVE_SCAN_ITEM && dev_native_scan_at(0x0203C0A4u)==DEV_NATIVE_SCAN_QUEST && dev_native_scan_at(0x020F14E8u)<0);
    uint32_t r[16]={0};DevNativeScanPlan plan;
    r[0]=BASE+1u;r[3]=0;r[1]=10;CHECK(dev_native_scan_plan(DEV_NATIVE_SCAN_ITEM,r,&plan)==DEV_NATIVE_SCAN_ALIGN);
    r[0]=BASE;r[1]=DEV_NATIVE_SCAN_MAX_ENTRIES+1u;CHECK(dev_native_scan_plan(DEV_NATIVE_SCAN_ITEM,r,&plan)==DEV_NATIVE_SCAN_COUNT);
    r[0]=0x0FFFFFF0u;r[1]=100;CHECK(dev_native_scan_plan(DEV_NATIVE_SCAN_ITEM,r,&plan)==DEV_NATIVE_SCAN_ADDRESS);
    r[2]=BASE+2u;r[14]=0;r[3]=4;CHECK(dev_native_scan_plan(DEV_NATIVE_SCAN_QUEST,r,&plan)==DEV_NATIVE_SCAN_ALIGN);
    for(unsigned s=0;s<DEV_NATIVE_SCANS;++s)CHECK(cases[s]>20000u && found[s]>5000u && found[s]<cases[s]);
    CHECK(exact_cases==cases[0]+cases[1]);
    printf("dev_native_scan checks=%llu item=%llu/%llu quest=%llu/%llu entries=%llu exact=%llu\n",checks,found[0],cases[0],found[1],cases[1],entries_seen,exact_cases);
    return 0;
}
