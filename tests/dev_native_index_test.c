#include "dev_native_bank.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <limits.h>
static unsigned checks,allocation_fail,allocation_calls;
static void* authored_malloc(size_t bytes){++allocation_calls;return allocation_fail?NULL:malloc(bytes);}
#define malloc authored_malloc
#include "../runtime/dev_native_bank.c"
#undef malloc
extern DevNativeSelection dev_native_select_reference(const DevNativeBank*,unsigned,uint32_t,unsigned,DevNativeBytesMatch,const NdsDispatchEntry**);
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"index check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
#define BASE 0x02000000u
static uint8_t live[2][262144];
static unsigned enabled_cpus=3;
typedef struct Visit {unsigned cpu;uint32_t address;size_t size;const uint8_t* expected;} Visit;
static Visit visits[2][4096];static unsigned counts[2],side;
static const uint8_t code_a[]={1,2,3,4},code_b[]={5,6,7,8},literal_a[]={9,10,11,12},literal_b[]={13,14,15,16};
static unsigned cpu0(void){return 0;}static unsigned cpu1(void){return 1;}
static void first(void){}static void second(void){}static void third(void){}
static int matches(unsigned cpu,uint32_t address,size_t size,const uint8_t* expected){
    CHECK(counts[side]<4096);
    visits[side][counts[side]++]=(Visit){cpu,address,size,expected};
    return cpu<2 && (enabled_cpus&(1u<<cpu)) && address>=BASE && size<=sizeof(live[0]) &&
        address-BASE<=sizeof(live[0])-size && !memcmp(live[cpu]+address-BASE,expected,size);
}
static void equivalent(const DevNativeIndex* index,const DevNativeBank* bank,unsigned cpu,uint32_t pc,unsigned thumb){
    const NdsDispatchEntry *a=(const NdsDispatchEntry*)1,*b=(const NdsDispatchEntry*)1;
    counts[0]=counts[1]=0;side=0;
    DevNativeSelection old=dev_native_select_reference(bank,cpu,pc,thumb,matches,&a);
    side=1;DevNativeSelection indexed=dev_native_select_indexed(index,bank,cpu,pc,thumb,matches,&b);
    CHECK(old==indexed && a==b);CHECK(counts[0]==counts[1]);
    for(unsigned i=0;i<counts[0];++i){
        CHECK(visits[0][i].cpu==visits[1][i].cpu && visits[0][i].address==visits[1][i].address &&
              visits[0][i].size==visits[1][i].size && visits[0][i].expected==visits[1][i].expected);
    }
}
static void exercise(DevNativeBank* bank){
    {
        DevNativeIndex* index=dev_native_index_create(bank,0);CHECK(index);
        CHECK(dev_native_index_bytes(index)<=32u*1024u*1024u);
        for(unsigned cpu=0;cpu<2;++cpu){
            const uint32_t probes[]={0,BASE-2,BASE-1,BASE,BASE+1,BASE+2,BASE+3,BASE+4,BASE+4092,BASE+4094,BASE+4095,BASE+4096,BASE+65534,BASE+65535,BASE+65536,UINT_MAX};
            for(unsigned i=0;i<sizeof(probes)/sizeof(*probes);++i)for(unsigned mode=0;mode<3;++mode)equivalent(index,bank,cpu,probes[i],mode);
        }
        memcpy(live[0],code_a,4);memcpy(live[0]+65536,literal_a,4);equivalent(index,bank,0,BASE,0);
        memcpy(live[0],code_b,4);equivalent(index,bank,0,BASE,0);
        memcpy(live[0]+65536,literal_b,4);equivalent(index,bank,0,BASE,0);
        live[0][65536]^=1;equivalent(index,bank,0,BASE,0);
        live[0][0]^=127;equivalent(index,bank,0,BASE,0);
        enabled_cpus=0;equivalent(index,bank,0,BASE,0);enabled_cpus=3;
        unsigned count=bank->count;bank->count--;equivalent(index,bank,0,BASE,0);bank->count=count;
        unsigned (*identity)(void)=bank->compiled_cpu;bank->compiled_cpu=cpu1;equivalent(index,bank,0,BASE,0);bank->compiled_cpu=identity;
        DevNativeBank clone=*bank;equivalent(index,&clone,0,BASE,0);
        const NdsDispatchEntry* entries=bank->entries;
        NdsDispatchEntry* copied=(NdsDispatchEntry*)malloc(bank->count*sizeof(*copied));CHECK(copied);
        memcpy(copied,entries,bank->count*sizeof(*copied));bank->entries=copied;
        equivalent(index,bank,0,BASE,0);bank->entries=entries;free(copied);
        const NdsDispatchEntry* found=(const NdsDispatchEntry*)1;
        equivalent(index,bank,2,BASE,0);
        CHECK(dev_native_select_indexed(index,bank,0,BASE,0,NULL,&found)==DEV_NATIVE_MISSING && !found);
        CHECK(dev_native_select_indexed(index,bank,0,BASE,0,matches,NULL)==DEV_NATIVE_MISSING);
        dev_native_index_destroy(index);
    }
}
int main(void){
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned i=0;i<sizeof(live[cpu]);i+=4)memcpy(live[cpu]+i,code_a,4);
    memcpy(live[0]+65536,literal_a,4);memcpy(live[1],code_b,4);memcpy(live[1]+65536,literal_b,4);
    const NdsStaticValidationRange da={BASE+65536,4,literal_a},db={BASE+65536,4,literal_b};
    NdsStaticValidation va={BASE,4,code_a,&da,1},vb={BASE,4,code_b,&da,1},vc={BASE,4,code_b,&db,1};
    NdsStaticValidation filler[512];NdsDispatchEntry rows[516];
    rows[0]=(NdsDispatchEntry){BASE,0,first,&va};rows[1]=(NdsDispatchEntry){BASE,0,second,&vb};
    rows[2]=(NdsDispatchEntry){BASE,0,third,&vc};rows[3]=(NdsDispatchEntry){BASE,1,first,&va};
    for(unsigned i=0;i<512;++i){filler[i]=(NdsStaticValidation){BASE+4+4*i,4,code_a,NULL,0};rows[4+i]=(NdsDispatchEntry){BASE+4+4*i,0,first,&filler[i]};}
    DevNativeBank bank={rows,516,cpu0};NdsDispatchEntry original[516];memcpy(original,rows,sizeof(rows));
    exercise(&bank);CHECK(!memcmp(original,rows,sizeof(rows)));
    /* Ambiguous versions and each original failure-precedence rule. */
    const NdsStaticValidation saved=va;const NdsDispatchEntry saved_row=rows[1];
    for(unsigned test=0;test<9;++test){
        va=saved;rows[1]=saved_row;memcpy(live[0],code_a,4);memcpy(live[0]+65536,literal_a,4);
        if(test==0)rows[1].fn=NULL;
        if(test==1){va.expected=code_b;rows[1].fn=NULL;}
        if(test==2)va.dependency_count=1025;
        if(test==3)va.dependencies=NULL;
        if(test==4)va.expected=NULL;
        if(test==5)va.size=0;
        if(test==6){va.addr=UINT_MAX-1u;va.size=8;}
        if(test==7)rows[1].validation=&va;
        if(test==8){va.dependencies=&db;rows[1].fn=NULL;}
        exercise(&bank);
    }
    va=saved;rows[1]=saved_row;
    /* More than65 equal versions: constructor must preserve the original error. */
    NdsDispatchEntry duplicates[516];
    for(unsigned i=0;i<66;++i)duplicates[i]=(NdsDispatchEntry){BASE,0,i==65?NULL:first,&va};
    for(unsigned i=66;i<516;++i)duplicates[i]=(NdsDispatchEntry){BASE+4*(i-65),0,first,&filler[i-66]};
    DevNativeBank many={duplicates,516,cpu0};exercise(&many);
    /* Sparse/unusual tables decline rather than inventing keys. */
    NdsStaticValidation odd={BASE+1,4,live[0]+1,NULL,0};
    NdsDispatchEntry unusual[]={{BASE+1,0,first,&odd},{UINT_MAX,1,first,&odd}};
    DevNativeBank sparse={unusual,2,cpu0};
    CHECK(!dev_native_index_create(&sparse,0));
    equivalent(NULL,&sparse,0,BASE+1,0);equivalent(NULL,&sparse,0,UINT_MAX,1);
    NdsDispatchEntry reversed[]={unusual[1],unusual[0]};DevNativeBank unsorted={reversed,2,cpu0};
    CHECK(!dev_native_index_create(&unsorted,0));
    unsigned allocation_before=allocation_calls;
    allocation_fail=1;CHECK(!dev_native_index_create(&bank,0));allocation_fail=0;
    CHECK(allocation_calls==allocation_before+1);
    /* Dense enough to pass sparse policy, but index allocation would exceed32MiB. */
    NdsDispatchEntry* oversized=(NdsDispatchEntry*)malloc(131072u*sizeof(*oversized));CHECK(oversized);
    for(unsigned page_no=0;page_no<2048;++page_no)for(unsigned slot=0;slot<64;++slot)
        oversized[page_no*64u+slot]=(NdsDispatchEntry){BASE+page_no*4096u+slot*4u,0,first,&va};
    DevNativeBank bounded={oversized,131072,cpu0};allocation_before=allocation_calls;
    CHECK(!dev_native_index_create(&bounded,0));CHECK(allocation_calls==allocation_before);
    free(oversized);
    equivalent(NULL,&bank,0,BASE,0);equivalent(NULL,NULL,0,BASE,0);
    CHECK(!dev_native_index_create(&bank,1));
    CHECK(!dev_native_index_create(&bank,2));
    DevNativeBank other={rows,516,cpu1};DevNativeIndex* cpu_index=dev_native_index_create(&other,1);CHECK(cpu_index);
    equivalent(cpu_index,&other,1,BASE,0);equivalent(cpu_index,&other,0,BASE,0);dev_native_index_destroy(cpu_index);
    dev_native_index_destroy(NULL);
    printf("DEV_NATIVE_INDEX_EQUIVALENCE_PASS checks=%u\n",checks);return 0;
}
