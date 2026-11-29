/* Authored check for runtime/dev_native_search.c. No game data: synthetic
 * lists in a small synthetic RAM, and a hand-written C model of the
 * documented fifteen-instruction routine, stepped one instruction at a time.
 * The native plan, applied at the routine's entry, must leave the same R0-R15,
 * CPSR (flags and mode bit) and retire the same instruction count. */
#include "dev_native_search.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native search check failed line %d\n",__LINE__);exit(1);}}while(0)
#define BASE 0x02000000u
#define SIZE 0x80000u
static uint8_t ram[SIZE];
static unsigned reads;
static int in_ram(uint32_t a,unsigned n){return a>=BASE && (uint64_t)a+n<=(uint64_t)BASE+SIZE;}
static uint32_t get(uint32_t a,unsigned n){CHECK(in_ram(a,n));uint32_t v=0;for(unsigned i=0;i<n;++i)v|=(uint32_t)ram[a-BASE+i]<<(8*i);return v;}
static void put(uint32_t a,uint32_t v,unsigned n){CHECK(in_ram(a,n));for(unsigned i=0;i<n;++i)ram[a-BASE+i]=(uint8_t)(v>>(8*i));}
/* The runtime's reader: plain RAM, naturally aligned, no side effects. */
static int plain(void* context,uint32_t a,unsigned n,uint32_t* v){
    (void)context;++reads;
    if((n!=2 && n!=4) || (a&(n-1u)) || !in_ram(a,n))return 0;
    *v=get(a,n);return 1;
}
/* Reference model. pc: index 0..14 of the routine, 15 = returned. ARMv5 loads:
 * an unaligned word load rotates, an odd halfword load rotates (both only for
 * completeness; the native plan refuses unaligned addresses). */
typedef struct Cpu {uint32_t r[16],cpsr;unsigned pc;uint64_t steps;} Cpu;
static uint32_t ldr(uint32_t a){uint32_t w=get(a&~3u,4),rot=(a&3u)*8u;return rot?(w>>rot)|(w<<(32u-rot)):w;}
static uint32_t ldrh(uint32_t a){uint32_t h=get(a&~1u,2);return (a&1u)?(h>>8)|(h<<24):h;}
static void cmp(Cpu* c,uint32_t a,uint32_t b){
    uint32_t res=a-b;
    c->cpsr=(c->cpsr&0x0FFFFFFFu)|(res&0x80000000u)|(res?0u:0x40000000u)|(a>=b?0x20000000u:0u)|
            (((a^b)&(a^res)&0x80000000u)?0x10000000u:0u);
}
static unsigned z(const Cpu* c){return (c->cpsr>>30)&1u;}
static unsigned carry(const Cpu* c){return (c->cpsr>>29)&1u;}
static void ret(Cpu* c){uint32_t lr=c->r[14];c->r[15]=lr&((lr&1u)?~1u:~3u);c->cpsr=(c->cpsr&~0x20u)|((lr&1u)<<5);c->pc=15;}
static void step(Cpu* c){
    uint32_t* r=c->r;
    switch(c->pc){
    case 0:r[12]=0;c->pc=1;break;
    case 1:c->pc=10;break;
    case 2:r[2]=ldr(r[0]+4u);c->pc=3;break;
    case 3:r[3]=ldr(r[2]+(r[12]<<2));c->pc=4;break;
    case 4:r[2]=ldr(r[3]);c->pc=5;break;
    case 5:r[2]=ldrh(r[2]);c->pc=6;break;
    case 6:cmp(c,r[2],r[1]);c->pc=7;break;
    case 7:if(z(c))r[0]=r[3];c->pc=8;break;
    case 8:if(z(c))ret(c);else c->pc=9;break;
    case 9:r[12]+=1;c->pc=10;break;
    case 10:r[2]=ldr(r[0]+8u);c->pc=11;break;
    case 11:cmp(c,r[12],r[2]);c->pc=12;break;
    case 12:c->pc=carry(c)?13:2;break;
    case 13:r[0]=0;c->pc=14;break;
    case 14:ret(c);break;
    default:CHECK(0);
    }
    if(c->pc<15)c->r[15]=DEV_NATIVE_SEARCH_ENTRY+4u*c->pc;
    ++c->steps;
}
static void reference(Cpu* c){while(c->pc!=15){step(c);CHECK(c->steps<100000000ull);}}
static void setup(Cpu* c,uint32_t list,uint32_t key,uint32_t lr,uint32_t cpsr){
    memset(c,0,sizeof(*c));
    for(unsigned i=0;i<16;++i)c->r[i]=0x5A5A0000u+0x111u*i;
    c->r[0]=list;c->r[1]=key;c->r[14]=lr;c->r[15]=DEV_NATIVE_SEARCH_ENTRY;c->cpsr=cpsr;
}
/* Run both from the same entry state; require identical results. */
static DevNativeSearchPlan compare(uint32_t list,uint32_t key,uint32_t lr,uint32_t cpsr){
    Cpu model,native;setup(&model,list,key,lr,cpsr);setup(&native,list,key,lr,cpsr);
    DevNativeSearchPlan plan;memset(&plan,0xCD,sizeof(plan));
    uint8_t before[256];memcpy(before,ram,sizeof(before));
    CHECK(dev_native_search_plan(native.r,plain,NULL,&plan)==DEV_NATIVE_SEARCH_OK);
    CHECK(!memcmp(before,ram,sizeof(before)));
    dev_native_search_apply(native.r,&native.cpsr,&plan);
    reference(&model);
    CHECK(!memcmp(model.r,native.r,sizeof(model.r)));
    CHECK(model.cpsr==native.cpsr);
    CHECK(model.steps==plan.instructions);
    /* The exit instruction the model took. */
    if(plan.found)CHECK((native.cpsr&0x40000000u) && model.r[0]==plan.entry);
    else CHECK(model.r[0]==0);
    return plan;
}
/* A list at `list`: +4 array pointer, +8 count; entry k -> record -> u16 id. */
static uint32_t next_free;
static uint32_t alloc(uint32_t n,uint32_t align){next_free=(next_free+align-1u)&~(align-1u);uint32_t a=next_free;next_free+=n;CHECK(in_ram(a,n));return a;}
static uint32_t make_list(const uint32_t* ids,uint32_t count){
    uint32_t list=alloc(12,4),array=alloc(4u*(count?count:1u),4);
    put(list,0xDEADBEEFu,4);put(list+4,array,4);put(list+8,count,4);
    for(uint32_t k=0;k<count;++k){
        uint32_t entry=alloc(8,4),name=alloc(4,2);
        put(array+4u*k,entry,4);put(entry,name,4);put(entry+4,0x77770000u+k,4);put(name,ids[k],2);put(name+2,0xFFFFu,2);
    }
    return list;
}
static uint32_t rng=12345u;
static uint32_t rnd(void){rng=rng*1664525u+1013904223u;return rng>>8;}
int main(void){
    next_free=BASE+0x100u;
    const uint32_t ids[]={5,9,9,12,0xFFFF,0};
    const uint32_t list=make_list(ids,6);
    const uint32_t arm_lr=0x020B4B28u,thumb_lr=0x020E3A39u;
    const uint32_t cpsrs[]={0x0000001Fu,0xF000001Fu,0x9800009Fu,0x60000013u,0x1000003Fu};
    for(unsigned c=0;c<sizeof(cpsrs)/sizeof(cpsrs[0]);++c){
        const uint32_t cpsr=cpsrs[c]&~0x20u; /* the routine is entered in ARM state */
        DevNativeSearchPlan p;
        p=compare(list,5,arm_lr,cpsr);CHECK(p.found && p.index==0 && p.instructions==12);
        p=compare(list,9,arm_lr,cpsr);CHECK(p.found && p.index==1);           /* duplicate key: first wins */
        p=compare(list,12,thumb_lr,cpsr);CHECK(p.found && p.index==3);
        p=compare(list,0xFFFF,arm_lr,cpsr);CHECK(p.found && p.index==4);
        p=compare(list,0,arm_lr,cpsr);CHECK(p.found && p.index==5 && p.instructions==12u+55u);
        p=compare(list,7,arm_lr,cpsr);CHECK(!p.found && p.count==6 && p.instructions==7u+66u);  /* miss */
        p=compare(list,0x10009u,thumb_lr,cpsr);CHECK(!p.found);              /* key above 16 bits never matches */
        p=compare(list,9,0x020B4B2Au,cpsr);CHECK(p.found);                    /* ARM lr with bit 1: bx clears it */
    }
    /* Count 0: miss, r3 unchanged, seven instructions. */
    const uint32_t empty=make_list(ids,0);
    DevNativeSearchPlan p=compare(empty,5,arm_lr,0x1Fu);CHECK(!p.found && p.instructions==7);
    /* Count 1 hit and miss. */
    const uint32_t one=make_list(ids+3,1);
    p=compare(one,12,arm_lr,0x1Fu);CHECK(p.found && p.index==0);
    p=compare(one,13,arm_lr,0x1Fu);CHECK(!p.found && p.instructions==18);
    /* All-duplicates list: the first entry always wins. */
    const uint32_t same[8]={42,42,42,42,42,42,42,42};
    const uint32_t dup=make_list(same,8);
    p=compare(dup,42,thumb_lr,0x1Fu);CHECK(p.found && p.index==0);
    /* Randomised lists: sizes 0..40, ids from a small range so that hits,
     * duplicates and misses all occur. */
    for(unsigned trial=0;trial<4000;++trial){
        uint32_t n=rnd()%41u,v[40];
        for(uint32_t k=0;k<n;++k)v[k]=rnd()%24u;
        if(next_free>BASE+SIZE-0x1000u)next_free=BASE+0x100u;
        const uint32_t l=make_list(v,n);
        for(unsigned q=0;q<4;++q)compare(l,rnd()%26u,(rnd()&1u)?arm_lr:thumb_lr,(rnd()&0xF0000000u)|0x1Fu);
    }
    /* The largest count handled natively: every slot points at one entry. */
    next_free=BASE+0x100u;
    const uint32_t big=alloc(12,4),array=alloc(4u*DEV_NATIVE_SEARCH_MAX_COUNT,4),entry=alloc(8,4),name=alloc(4,2);
    put(big+4,array,4);put(big+8,DEV_NATIVE_SEARCH_MAX_COUNT,4);put(entry,name,4);put(name,3,2);
    for(uint32_t k=0;k<DEV_NATIVE_SEARCH_MAX_COUNT;++k)put(array+4u*k,entry,4);
    p=compare(big,4,arm_lr,0x1Fu);CHECK(!p.found && p.instructions==7u+11u*DEV_NATIVE_SEARCH_MAX_COUNT);
    p=compare(big,3,arm_lr,0x1Fu);CHECK(p.found && p.index==0);
    /* Fallbacks: nothing is decided and the guest loop runs instead. */
    Cpu c;DevNativeSearchPlan q;
    put(big+8,DEV_NATIVE_SEARCH_MAX_COUNT+1u,4);
    setup(&c,big,4,arm_lr,0x1Fu);CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_COUNT);
    put(big+8,0xFFFFFFFFu,4);
    CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_COUNT);
    put(big+8,2,4);
    setup(&c,big+2u,4,arm_lr,0x1Fu);CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_MEMORY); /* unaligned list */
    setup(&c,0x04000000u,4,arm_lr,0x1Fu);CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_MEMORY); /* not RAM */
    put(big+4,array+1u,4);
    setup(&c,big,4,arm_lr,0x1Fu);CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_MEMORY); /* unaligned array */
    put(big+4,array,4);put(array+4,entry+2u,4);
    CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_MEMORY);                              /* unaligned entry */
    put(array+4,entry,4);put(entry,name+1u,4);
    CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_MEMORY);                              /* odd id address */
    put(entry,0x06000000u,4);
    CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_MEMORY);                              /* id outside RAM */
    /* A fallback on a later entry still refuses the whole search (no partial result). */
    put(entry,name,4);put(name,3,2);
    const uint32_t entry2=alloc(8,4);put(entry2,0x08000000u,4);put(array+4,entry2,4);
    setup(&c,big,4,arm_lr,0x1Fu);CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_MEMORY);
    setup(&c,big,3,arm_lr,0x1Fu);CHECK(dev_native_search_plan(c.r,plain,NULL,&q)==DEV_NATIVE_SEARCH_OK && q.found && q.index==0);
    /* The encodings are the documented instructions (spot checks of fields). */
    CHECK(dev_native_search_words[3]==0xE792310Cu && dev_native_search_words[12]==0x3AFFFFF4u);
    CHECK(DEV_NATIVE_SEARCH_ENTRY+4u*8u==DEV_NATIVE_SEARCH_MATCH_EXIT && DEV_NATIVE_SEARCH_ENTRY+4u*14u==DEV_NATIVE_SEARCH_MISS_EXIT);
    printf("dev_native_search checks=%llu reads=%u\n",checks,reads);
    return 0;
}
