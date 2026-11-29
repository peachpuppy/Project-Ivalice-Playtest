/* Actual production fetch helpers, authored memory only, no guest execution. */
#include "dev_boot.h"
#include "dev_cp15.h"
#include "dev_wram.h"
#include "dev_perf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const DevBootProfile* profile;
static uint8_t* memory[16];
static DevCp15 cp15;
static unsigned dma_bus,wram_control;
#include "dev_fetch_validation.inc"
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"fetch validation check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static DevBootProfile setup;
static DevRamRegion regions[16];
static uint8_t main_ram[0x400000],low_ram[0x10000];
static uint8_t shared_ram[0x8000],private_ram[0x10000];
static uint8_t small_a[64],small_b[64],expected[0x10010];
/* Independent old byte loop: same current live mappings, no saved result. */
static int old_bytes(unsigned cpu,uint32_t a,size_t n,const uint8_t* bytes){
    if(!n || !bytes || (uint64_t)n>0x100000000ull-(uint64_t)a)return 0;
    for(size_t i=0;i<n;++i){const uint8_t* p=view(cpu,a+(uint32_t)i,DEV_FETCH);if(!p || *p!=bytes[i])return 0;}
    return 1;
}
static void expect(unsigned cpu,uint32_t a,size_t n,const uint8_t* bytes,int wanted){
    int old=old_bytes(cpu,a,n,bytes),actual=valid_bytes(cpu,a,n,bytes);
    CHECK(old==wanted);CHECK(actual==old);
}
static void pattern(uint8_t* bytes,size_t n,unsigned seed){for(size_t i=0;i<n;++i)bytes[i]=(uint8_t)(seed+i*13u+(i>>8)*29u);}
static void fresh(void){
    memset(&setup,0,sizeof(setup));memset(regions,0,sizeof(regions));memset(memory,0,sizeof(memory));
    setup.ram=regions;profile=&setup;dma_bus=wram_control=0;dev_cp15_reset(&cp15);
}
static void region(uint32_t base,size_t size,unsigned mask,unsigned permissions,uint8_t* bytes){
    size_t i=setup.ram_count;CHECK(i<16 && size<=UINT32_MAX);
    regions[i]=(DevRamRegion){base,(uint32_t)size,mask,permissions};memory[i]=bytes;++setup.ram_count;
}
static void cp_write(uint32_t n,uint32_t m,uint32_t o,uint32_t value){CHECK(dev_cp15_write(&cp15,0,15,0,n,m,o,value)==DEV_CP15_OK);}
static void snapshot(unsigned cpu,uint32_t a,size_t n,uint8_t* out){
    CHECK((uint64_t)n<=0x100000000ull-(uint64_t)a);
    for(size_t i=0;i<n;++i){const uint8_t* p=view(cpu,a+(uint32_t)i,DEV_FETCH);CHECK(p!=NULL);out[i]=*p;}
}
static void exercise(unsigned cpu,uint32_t a,size_t n){
    CHECK(n && n<=sizeof(expected));snapshot(cpu,a,n,expected);expect(cpu,a,n,expected,1);
    size_t positions[3]={0,n-1,0x1000u-(a&0xfffu)};
    for(unsigned i=0;i<3;++i){size_t at=positions[i];if(at>=n)continue;expected[at]^=0x80u;expect(cpu,a,n,expected,0);expected[at]^=0x80u;}
}
static void ordinary(void){
    fresh();pattern(low_ram,sizeof(low_ram),7);region(0x01000000u,sizeof(low_ram),3,DEV_R|DEV_W|DEV_X,low_ram);
    exercise(0,0x01000003u,1);exercise(1,0x01000003u,4095);exercise(0,0x01000003u,4096);
    exercise(0,0x01000003u,4097);exercise(0,0x01000ffdu,0x3007);
    expect(0,0x01000000u,0,expected,0);expect(0,0x01000000u,1,NULL,0);
    /* Adjacent short allocations inside a page must use one-byte fallback. */
    fresh();pattern(small_a,sizeof(small_a),11);pattern(small_b,sizeof(small_b),91);
    region(0x01000100u,7,3,DEV_R|DEV_X,small_a);region(0x01000107u,11,3,DEV_R|DEV_X,small_b);
    exercise(0,0x01000103u,12);snapshot(0,0x01000103u,12,expected);
    regions[1].permissions=DEV_R;expect(0,0x01000103u,12,expected,0);
    regions[1].permissions=DEV_X;expect(0,0x01000103u,12,expected,0);
    regions[1].permissions=DEV_R|DEV_X;regions[1].base++;expect(0,0x01000103u,12,expected,0);
    regions[1].base--;regions[1].cpu_mask=2;expect(0,0x01000103u,12,expected,0);expect(1,0x01000103u,12,expected,1);
}
static void short_spans(void){
    fresh();pattern(low_ram,sizeof(low_ram),43);
    region(0x01000000u,sizeof(low_ram),3,DEV_R|DEV_X,low_ram);
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned alignment=0;alignment<8;++alignment)
        for(unsigned length=1;length<=8;++length){
            uint32_t address=0x01000000u+alignment;
            // Deliberately vary alignment of both compared host pointers.
            uint8_t* bytes=expected+7-alignment;
            snapshot(cpu,address,length,bytes);expect(cpu,address,length,bytes,1);
            for(unsigned index=0;index<length;++index){
                bytes[index]^=0x40;expect(cpu,address,length,bytes,0);bytes[index]^=0x40;
            }
        }
    // Tiny compares split at an executable mapping edge, never read beyond it.
    for(unsigned length=2;length<=4;length+=2){
        fresh();region(0x01000100u,1,3,DEV_R|DEV_X,small_a);
        region(0x01000101u,length-1,3,DEV_R|DEV_X,small_b);
        exercise(0,0x01000100u,length);
        snapshot(0,0x01000100u,length,expected);
        regions[1].permissions=DEV_R;expect(0,0x01000100u,length,expected,0);
    }
}
static void tcm(void){
    fresh();memset(low_ram,0x31,sizeof(low_ram));region(0,sizeof(low_ram),3,DEV_R|DEV_W|DEV_X,low_ram);
    pattern(cp15.itcm,sizeof(cp15.itcm),151);
    cp_write(9,1,1,0x0e);cp_write(1,0,0,0x42078); /*64KiB window,32KiB physical.*/
    CHECK(view(0,0x7fffu,DEV_FETCH)==cp15.itcm+0x7fff);CHECK(view(0,0x8000u,DEV_FETCH)==cp15.itcm);
    exercise(0,0x7ffdu,12);snapshot(0,0x7ffdu,12,expected);cp15.itcm[0]^=1;
    expect(0,0x7ffdu,12,expected,0);cp15.itcm[0]^=1;expect(0,0x7ffdu,12,expected,1);
    cp_write(9,1,1,0x06); /*4KiB configured end: next bytes are ordinary RAM.*/
    CHECK(view(0,0xfffu,DEV_FETCH)==cp15.itcm+0xfff);CHECK(view(0,0x1000u,DEV_FETCH)==low_ram+0x1000);exercise(0,0xffdu,12);
    memset(cp15.itcm,0xa5,sizeof(cp15.itcm));snapshot(0,4,8,expected);expect(0,4,8,expected,1);
    cp_write(1,0,0,0xc2078);CHECK(view(0,4,DEV_FETCH)==low_ram+4);expect(0,4,8,expected,0);exercise(0,4,8);
    cp_write(1,0,0,0x42078);CHECK(view(0,4,DEV_FETCH)==cp15.itcm+4);
    CHECK(view(1,4,DEV_FETCH)==low_ram+4);exercise(1,4,8);
    dma_bus=1;CHECK(view(0,4,DEV_FETCH)==low_ram+4);exercise(0,4,8);dma_bus=0;CHECK(view(0,4,DEV_FETCH)==cp15.itcm+4);
    /*DTCM never supplies fetches, including overlap with ITCM.*/
    cp_write(9,1,0,0x0a);cp_write(1,0,0,0x12078);memset(cp15.dtcm,0x5a,sizeof(cp15.dtcm));
    CHECK(view(0,4,DEV_FETCH)==low_ram+4);exercise(0,4,8);cp_write(1,0,0,0x52078);CHECK(view(0,4,DEV_FETCH)==cp15.itcm+4);exercise(0,4,8);
    cp_write(9,1,1,0x2e);cp_write(1,0,0,0x42078); /*4GiB legal window.*/
    CHECK(view(0,UINT32_MAX,DEV_FETCH)==cp15.itcm+0x7fff);exercise(0,UINT32_MAX,1);exercise(0,0xfffffffcu,4);
    expect(0,0xfffffffcu,5,expected,0);expect(0,1,SIZE_MAX,expected,0);
}
static void mirrors(void){
    fresh();pattern(main_ram,sizeof(main_ram),17);pattern(small_a,sizeof(small_a),221);setup.main_ram_mirrors=1;
    region(0x02000000u,sizeof(main_ram),3,DEV_R|DEV_W|DEV_X,main_ram);region(0x03000000u,sizeof(small_a),3,DEV_R|DEV_X,small_a);
    CHECK(view(0,0x023fffffu,DEV_FETCH)==main_ram+0x3fffff);CHECK(view(0,0x02400000u,DEV_FETCH)==main_ram);
    exercise(0,0x023ffffdu,12);snapshot(0,0x023ffffdu,12,expected);main_ram[0]^=1;expect(0,0x023ffffdu,12,expected,0);main_ram[0]^=1;
    exercise(1,0x027ffffdu,12);exercise(0,0x02fffffdu,12);snapshot(0,0x02fffffdu,12,expected);
    regions[1].permissions=DEV_R;expect(0,0x02fffffdu,12,expected,0);
}
static void wram_setup(void){
    fresh();setup.ds_wram=1;pattern(shared_ram,sizeof(shared_ram),23);pattern(private_ram,sizeof(private_ram),173);
    region(0x03000000u,sizeof(shared_ram),3,DEV_R|DEV_W|DEV_X,shared_ram);region(0x03800000u,sizeof(private_ram),2,DEV_R|DEV_W|DEV_X,private_ram);
}
static void wram(void){
    wram_setup();
    for(unsigned control=0;control<4;++control){
        wram_control=control;
        if(control==3){CHECK(view(0,0x03000004u,DEV_FETCH)==NULL);expect(0,0x03000004u,4,expected,0);}
        else{size_t bank=control==1?0x4000u:0;CHECK(view(0,0x03000004u,DEV_FETCH)==shared_ram+bank+4);exercise(0,control?0x03003ffdu:0x03007ffdu,12);}
        if(control==0){CHECK(view(1,0x03000004u,DEV_FETCH)==private_ram+4);exercise(1,0x0300fffdu,12);}
        else{size_t bank=control==2?0x4000u:0;CHECK(view(1,0x03000004u,DEV_FETCH)==shared_ram+bank+4);exercise(1,control==3?0x03007ffdu:0x03003ffdu,12);}
        CHECK(view(1,0x03800004u,DEV_FETCH)==private_ram+4);exercise(1,0x0380fffdu,12);exercise(1,0x037ffffdu,12);
        exercise(1,0x03fffffcu,4);snapshot(1,0x03fffffcu,4,expected);expect(1,0x03fffffcu,5,expected,0);
    }
    memset(shared_ram,0x11,0x4000);memset(shared_ram+0x4000,0x77,0x4000);uint8_t bank_one[8];
    wram_control=1;snapshot(0,0x03000004u,sizeof(bank_one),bank_one);wram_control=2;
    expect(0,0x03000004u,sizeof(bank_one),bank_one,0);exercise(0,0x03000004u,8);
    wram_control=1;expect(0,0x03000004u,sizeof(bank_one),bank_one,1);
}
static unsigned cpu0(void){return 0;}
static void first(void){}static void second(void){}
static void selection(DevNativeBank* bank,DevNativeSelection wanted,void (*wanted_function)(void)){
    const NdsDispatchEntry *actual=NULL,*reference=NULL;
    DevNativeSelection a=dev_native_select(bank,0,0x01000ffcu,0,valid_bytes,&actual);
    DevNativeSelection b=dev_native_select(bank,0,0x01000ffcu,0,old_bytes,&reference);
    CHECK(a==wanted && b==wanted);CHECK(actual==reference);
    if(wanted_function)CHECK(actual && actual->fn==wanted_function);else CHECK(!actual);
}
static void versions(void){
    wram_setup();pattern(low_ram,sizeof(low_ram),29);region(0x01000000u,sizeof(low_ram),3,DEV_R|DEV_W|DEV_X,low_ram);
    memset(shared_ram,0x11,0x4000);memset(shared_ram+0x4000,0x77,0x4000);
    uint8_t code[8],bytes_a[8],bytes_b[8];snapshot(0,0x01000ffcu,sizeof(code),code);
    wram_control=1;snapshot(0,0x03003ffcu,sizeof(bytes_a),bytes_a);wram_control=2;snapshot(0,0x03003ffcu,sizeof(bytes_b),bytes_b);
    CHECK(memcmp(bytes_a,bytes_b,sizeof(bytes_a))!=0);
    NdsStaticValidationRange da={0x03003ffcu,(uint32_t)sizeof(bytes_a),bytes_a},db={0x03003ffcu,(uint32_t)sizeof(bytes_b),bytes_b};
    NdsStaticValidation va={0x01000ffcu,(uint32_t)sizeof(code),code,&da,1},vb={0x01000ffcu,(uint32_t)sizeof(code),code,&db,1};
    NdsDispatchEntry entries[2]={{0x01000ffcu,0,first,&va},{0x01000ffcu,0,second,&vb}};DevNativeBank bank={entries,2,cpu0};
    wram_control=1;selection(&bank,DEV_NATIVE_MATCH,first);wram_control=2;selection(&bank,DEV_NATIVE_MATCH,second);
    shared_ram[0]^=1;selection(&bank,DEV_NATIVE_DEPENDENCY_CHANGED,NULL);shared_ram[0]^=1;selection(&bank,DEV_NATIVE_MATCH,second);
    low_ram[0x1000]^=1;selection(&bank,DEV_NATIVE_CODE_CHANGED,NULL);low_ram[0x1000]^=1;wram_control=1;selection(&bank,DEV_NATIVE_MATCH,first);
}
int main(void){ordinary();short_spans();tcm();mirrors();wram();versions();printf("DEV_FETCH_VALIDATION_PASS checks=%u\n",checks);return 0;}
