/* Authored RAM-read equivalence cases; generated prefixes are public source only. */

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dev_cp15.h"
#include "dev_wram.h"
enum {DEV_R=1,DEV_W=2,DEV_X=4};
typedef struct DevRamRegion {uint32_t base,size,cpu_mask,permissions;} DevRamRegion;
typedef struct TestProfile {const DevRamRegion* ram;size_t ram_count;unsigned ds_wram,main_ram_mirrors;} TestProfile;
static TestProfile fixture,*profile=&fixture;
static DevRamRegion regions[16];
static uint8_t* memory[16];
static DevCp15 cp15;
static unsigned active,dma_bus,wram_control;
static unsigned last_bus_width,last_bus_write;
static uint32_t last_bus_address,last_bus_value;
static unsigned long long cases,fast_hits,partial_faults,wrap_faults;
static jmp_buf escape;
static unsigned fault;
static void require(int ok,const char* reason){
    if(ok)return;
    fault=!strcmp(reason,"bus address wrap")?1:2;
    longjmp(escape,1);
}

/* Stand-in for the runtime's lean-region flag (runtime/dev_region_lean.h); a device read clears it. */
static struct {int ok;} ivalice_region_lean_v1;
/* The device-page shortcut (runtime/dev_bus_fast.inc) is off here; tests/dev_bus_fast_test.c covers it. */
static int bus_fast_device(unsigned writing,uint32_t a,unsigned n){(void)writing;(void)a;(void)n;return 0;}
static void bus_device_checked(unsigned writing,uint32_t a,unsigned n,unsigned mapped){(void)writing;(void)a;(void)n;(void)mapped;}
#include "dev_ram_read_equivalence.inc"

static uint32_t random_state=0x815f3c71u;
static uint32_t next_random(void){random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;return random_state;}
static void clear_regions(void){for(size_t i=0;i<fixture.ram_count;++i)free(memory[i]);memset(&fixture,0,sizeof(fixture));fixture.ram=regions;}
static void region(uint32_t a,uint32_t n,unsigned cpus,unsigned perms){
    size_t i=fixture.ram_count++;assert(i<16);regions[i]=(DevRamRegion){a,n,cpus,perms};
    memory[i]=(uint8_t*)malloc(n);assert(memory[i]);for(uint32_t k=0;k<n;++k)memory[i][k]=(uint8_t)next_random();
}
typedef struct Result {uint32_t value;unsigned fault;} Result;
static Result run(unsigned fresh,uint32_t a,unsigned n){
    volatile uint32_t value=0;fault=0;
    if(!setjmp(escape))value=fresh?read_new(a,n):read_old(a,n);
    assert(last_bus_address==a && last_bus_width==n && last_bus_write==0 && last_bus_value==0);
    return (Result){value,fault};
}
static void check(uint32_t a,unsigned n){
    Result before=run(0,a,n),after=run(1,a,n);++cases;
    if(before.value!=after.value || before.fault!=after.fault){fprintf(stderr,"Mismatch a=%08x n=%u cpu=%u dma=%u control=%08x dtcm=%08x itcm=%08x wram=%u\n",a,n,active,dma_bus,cp15.control,cp15.region[0],cp15.region[1],wram_control);exit(1);}
    partial_faults+=after.fault==2;wrap_faults+=after.fault==1;
}
static void around(uint32_t a){for(unsigned offset=0;offset<9;++offset){uint32_t b=a+offset-4;check(b,1);check(b,2);check(b,4);}}
static void configure(unsigned enables,unsigned loads,uint32_t dtcm,uint32_t itcm){
    uint32_t control=0x2078u | ((enables&1u)<<16) | ((enables&2u)<<17) | ((loads&1u)<<17) | ((loads&2u)<<18);
    assert(dev_cp15_write(&cp15,0,15,0,9,1,0,dtcm)==DEV_CP15_OK);
    assert(dev_cp15_write(&cp15,0,15,0,9,1,1,itcm)==DEV_CP15_OK);
    assert(dev_cp15_write(&cp15,0,15,0,1,0,0,control)==DEV_CP15_OK);
}
int main(void){
    dev_cp15_reset(&cp15);
    for(size_t i=0;i<sizeof(cp15.itcm);++i)cp15.itcm[i]=(uint8_t)next_random();
    for(size_t i=0;i<sizeof(cp15.dtcm);++i)cp15.dtcm[i]=(uint8_t)next_random();
    clear_regions();fixture.ds_wram=fixture.main_ram_mirrors=1;
    region(0x02000000,0x400000,3,DEV_R|DEV_W|DEV_X);
    region(0x03000000,0x8000,3,DEV_R|DEV_W);
    region(0x03800000,0x10000,2,DEV_R|DEV_W);
    region(0,0x20000,3,DEV_R|DEV_W);
    const uint32_t edges[]={0,0x1000,0x4000,0x8000,0x10000,0x20000,0x02000000,0x02400000,0x027c0000,0x027c4000,0x02800000,0x03000000,0x03004000,0x03008000,0x03800000,0x03810000,0x04000000,0x04000240,0x05000000,0xffff0000,0xffffffff};
    const uint32_t dtcms[]={0x027c000au,0x02000006u,0x02001006u,0x0000000eu,0x0001000au,0xffff000au};
    const uint32_t itcms[]={0x6,0xc,0x12,0x2e};
    for(active=0;active<2;++active)for(dma_bus=0;dma_bus<2;++dma_bus)for(wram_control=0;wram_control<4;++wram_control)
    for(unsigned enable=0;enable<4;++enable)for(unsigned load=0;load<4;++load)
    for(unsigned d=0;d<sizeof(dtcms)/sizeof(*dtcms);++d)for(unsigned t=0;t<sizeof(itcms)/sizeof(*itcms);++t){
        configure(enable,load,dtcms[d],itcms[t]);
        for(unsigned i=0;i<sizeof(edges)/sizeof(*edges);++i)around(edges[i]);
        around(dtcms[d]&0xfffff000u);
        around((dtcms[d]&0xfffff000u)+(uint32_t)(512ull<<((dtcms[d]>>1)&31u)));
        around((uint32_t)(512ull<<((itcms[t]>>1)&31u)));
        for(unsigned i=0;i<24;++i){uint32_t a=(i&1)?0x02000000u+(next_random()&0x1ffffffu):next_random();check(a,2);check(a,4);}
    }
    /* Accepted profiles can have sub-page descriptors, gaps, CPU masks,
     * permissions, and adjacent allocations with different backing. */
    clear_regions();
    region(0x100001,3,3,DEV_R);region(0x100004,9,3,DEV_R|DEV_X);
    region(0x101000,7,1,DEV_W);region(0x101000,7,2,DEV_R);
    region(0x102002,1,3,DEV_R);region(0x102004,2,3,DEV_R);
    region(0x103000,4096,3,DEV_R);region(0x104000,4,3,DEV_R);
    region(0x04000240,8,3,DEV_R);region(0xfffffffcu,4,3,DEV_R);
    configure(0,0,0x027c000a,0xc);
    for(active=0;active<2;++active)for(dma_bus=0;dma_bus<2;++dma_bus){
        for(uint32_t a=0x0ffffc;a<0x104008;++a){check(a,1);check(a,2);check(a,4);}
        around(0x04000240);around(0xfffffffc);
    }
    /* Dynamic remap/load-mode/ownership changes are observed on every read. */
    clear_regions();fixture.ds_wram=fixture.main_ram_mirrors=1;
    region(0x02000000,0x400000,3,DEV_R|DEV_W);region(0x03000000,0x8000,3,DEV_R|DEV_W);region(0x03800000,0x10000,2,DEV_R|DEV_W);
    for(unsigned i=0;i<5000;++i){active=i&1;dma_bus=(i>>1)&1;wram_control=(i>>2)&3;configure((i>>4)&3,(i>>6)&3,(i&256)?0x0200000a:0x027c000a,0xc);check(0x02000003,4);check(0x027c0002,2);check(0x03000001,4);}
    clear_regions();
    assert(fast_hits && partial_faults && wrap_faults);
    printf("PASS cases=%llu fast_hits=%llu partial_faults=%llu wrap_faults=%llu\n",cases,fast_hits,partial_faults,wrap_faults);
    return 0;
}
