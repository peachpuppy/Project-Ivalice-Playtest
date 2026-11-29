#include "dev_native_bank.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"Native bank check failed line %d\n",__LINE__);exit(1);}}while(0)
static unsigned checks,called;static uint8_t live[73728+384];static unsigned available=sizeof(live);
static uint32_t live_base=0x01000000u;
static unsigned cpu0(void){return 0;}static unsigned cpu1(void){return 1;}
static void first(void){called=1;}static void second(void){called=2;}static void third(void){called=3;}
static int matches(unsigned cpu,uint32_t addr,size_t size,const uint8_t* bytes){
    return cpu==0 && addr>=live_base && size && size<=available &&
           addr-live_base<=available-size && !memcmp(live+addr-live_base,bytes,size);
}
int main(void){
    const uint8_t code_a[4]={1,2,3,4},code_b[4]={5,6,7,8},literal_a[4]={9,10,11,12},literal_b[4]={13,14,15,16};
    const NdsStaticValidationRange dep_a={0x01000010u,4,literal_a},dep_b={0x01000010u,4,literal_b};
    const NdsStaticValidation va={0x01000000u,4,code_a,&dep_a,1};
    const NdsStaticValidation vb={0x01000000u,4,code_b,&dep_a,1};
    const NdsStaticValidation vc={0x01000000u,4,code_b,&dep_b,1};
    const NdsDispatchEntry a={0x01000000u,0,first,&va};
    const NdsDispatchEntry more[]={{0x01000000u,0,second,&vb},{0x01000000u,0,third,&vc}};
    DevNativeBank bank={&a,1,cpu0},extra={more,2,cpu0};NdsDispatchEntry storage[4];const NdsDispatchEntry* found=NULL;
    CHECK(dev_boot_merge_bank(&bank,&extra,storage,4));CHECK(bank.count==3);
    CHECK(dev_native_select(&bank,0,0x01000000u,0,matches,&found)==DEV_NATIVE_CODE_CHANGED && !found);
    memcpy(live,code_a,4);memcpy(live+16,literal_a,4);
    CHECK(dev_native_select(&bank,0,0x01000000u,0,matches,&found)==DEV_NATIVE_MATCH);found->fn();CHECK(called==1);
    memcpy(live,code_b,4);
    CHECK(dev_native_select(&bank,0,0x01000000u,0,matches,&found)==DEV_NATIVE_MATCH);found->fn();CHECK(called==2);
    memcpy(live+16,literal_b,4);
    CHECK(dev_native_select(&bank,0,0x01000000u,0,matches,&found)==DEV_NATIVE_MATCH);found->fn();CHECK(called==3);
    /* Reusing the same PC cannot retain the old native function or literal. */
    memcpy(live,code_a,4);memcpy(live+16,literal_a,4);
    CHECK(dev_native_select(&bank,0,0x01000000u,0,matches,&found)==DEV_NATIVE_MATCH && found->fn==first);
    live[16]^=1;CHECK(dev_native_select(&bank,0,0x01000000u,0,matches,&found)==DEV_NATIVE_DEPENDENCY_CHANGED && !found);
    available=0;CHECK(dev_native_select(&bank,0,0x01000000u,0,matches,&found)==DEV_NATIVE_CODE_CHANGED && !found);available=sizeof(live);
    CHECK(dev_native_select(&bank,0,0x01000000u,1,matches,&found)==DEV_NATIVE_MISSING);
    CHECK(dev_native_select(&bank,0,0x01000004u,0,matches,&found)==DEV_NATIVE_MISSING);
    CHECK(dev_native_select(&bank,1,0x01000000u,0,matches,&found)==DEV_NATIVE_CODE_CHANGED);
    DevNativeBank wrong={more,2,cpu1};CHECK(!dev_boot_merge_bank(&bank,&wrong,storage,4));
    CHECK(!dev_boot_merge_bank(&bank,&extra,storage,4));
    NdsStaticValidation bad=va;bad.dependency_count=1025;NdsDispatchEntry malformed=a;malformed.validation=&bad;
    DevNativeBank single={&malformed,1,cpu0};
    CHECK(dev_native_select(&single,0,0x01000000u,0,matches,&found)==DEV_NATIVE_BAD_DEPENDENCIES);
    bad=va;bad.dependencies=NULL;CHECK(dev_native_select(&single,0,0x01000000u,0,matches,&found)==DEV_NATIVE_BAD_DEPENDENCIES);
    malformed.fn=NULL;CHECK(dev_native_select(&single,0,0x01000000u,0,matches,&found)==DEV_NATIVE_BAD_FUNCTION);
    malformed=a;bad=va;bad.size=2;malformed.validation=&bad;
    CHECK(dev_native_select(&single,0,0x01000000u,0,matches,&found)==DEV_NATIVE_CODE_CHANGED);
    NdsDispatchEntry many[66],merged[67];for(unsigned i=0;i<66;++i)many[i]=a;
    DevNativeBank too_many={many,66,cpu0},one={&a,1,cpu0};CHECK(!dev_boot_merge_bank(&one,&too_many,merged,67));
    /* More than 256 bank appends retain mode, code-version and dependency selection. */
    NdsDispatchEntry large_storage[2][264];DevNativeBank large={&a,1,cpu0};
    for(unsigned i=0;i<258;++i){
        NdsDispatchEntry filler={0x01000100u+4u*i,0,first,&va};
        DevNativeBank next={&filler,1,cpu0};
        CHECK(dev_boot_merge_bank(&large,&next,large_storage[i%2],264));
    }
    NdsDispatchEntry versions[]={{0x01000000u,0,second,&vb},{0x01000000u,0,third,&vc},{0x01000000u,1,first,&va}};
    DevNativeBank next_versions={versions,3,cpu0};
    CHECK(dev_boot_merge_bank(&large,&next_versions,large_storage[0],264));CHECK(large.count==262);
    memcpy(live,code_b,4);memcpy(live+16,literal_b,4);
    CHECK(dev_native_select(&large,0,0x01000000u,0,matches,&found)==DEV_NATIVE_MATCH && found->fn==third);
    memcpy(live+16,literal_a,4);
    CHECK(dev_native_select(&large,0,0x01000000u,0,matches,&found)==DEV_NATIVE_MATCH && found->fn==second);
    memcpy(live,code_a,4);
    CHECK(dev_native_select(&large,0,0x01000000u,1,matches,&found)==DEV_NATIVE_MATCH && found->fn==first);
    live[16]^=1;CHECK(dev_native_select(&large,0,0x01000000u,0,matches,&found)==DEV_NATIVE_DEPENDENCY_CHANGED && !found);
    live[0]^=1;CHECK(dev_native_select(&large,0,0x01000000u,1,matches,&found)==DEV_NATIVE_CODE_CHANGED && !found);
    CHECK(dev_native_select(&large,1,0x01000000u,0,matches,&found)==DEV_NATIVE_CODE_CHANGED);
    /* Same-PC versions at the last initialized word of a >64KiB image. */
    live_base=0x02300000u;available=68832u+384u;
    const NdsStaticValidationRange end_dep_a={0x02300000u+68824u,4,literal_a};
    const NdsStaticValidationRange end_dep_b={0x02300000u+68824u,4,literal_b};
    const NdsStaticValidation end_a={0x02300000u+68828u,4,code_a,&end_dep_a,1};
    const NdsStaticValidation end_b={0x02300000u+68828u,4,code_b,&end_dep_b,1};
    const NdsDispatchEntry end_rows[]={{0x02300000u+68828u,0,first,&end_a},
        {0x02300000u+68828u,0,second,&end_b},{0x02300000u+68828u,1,third,&end_a}};
    DevNativeBank end_bank={end_rows,3,cpu0};
    memcpy(live+68828,code_a,4);memcpy(live+68824,literal_a,4);
    CHECK(dev_native_select(&end_bank,0,live_base+68828u,0,matches,&found)==DEV_NATIVE_MATCH && found->fn==first);
    live[68832]=255; /* BSS is writable and is not compiler-input validation. */
    CHECK(dev_native_select(&end_bank,0,live_base+68828u,1,matches,&found)==DEV_NATIVE_MATCH && found->fn==third);
    memcpy(live+68828,code_b,4);memcpy(live+68824,literal_b,4);
    CHECK(dev_native_select(&end_bank,0,live_base+68828u,0,matches,&found)==DEV_NATIVE_MATCH && found->fn==second);
    live[68824]^=1;
    CHECK(dev_native_select(&end_bank,0,live_base+68828u,0,matches,&found)==DEV_NATIVE_DEPENDENCY_CHANGED && !found);
    available=68830;
    CHECK(dev_native_select(&end_bank,0,live_base+68828u,0,matches,&found)==DEV_NATIVE_CODE_CHANGED && !found);
    available=sizeof(live);live[68831]^=1;
    CHECK(dev_native_select(&end_bank,0,live_base+68828u,0,matches,&found)==DEV_NATIVE_CODE_CHANGED && !found);
    printf("DEV_NATIVE_BANK_PASS checks=%u\n",checks);return 0;
}
