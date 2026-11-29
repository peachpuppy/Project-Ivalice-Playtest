#include "dev_wram.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"WRAM check failed line %d\n",__LINE__);exit(1);}}while(0)
static unsigned checks;
int main(void){
    /* Expected bank bases for ARM9,ARM7, independently listed per WRAMCNT. */
    const uint32_t bases[4][2]={{0x03000000,0x03800000},{0x03004000,0x03000000},{0x03000000,0x03004000},{0,0x03000000}};
    uint32_t result=0;
    for(unsigned mode=0;mode<4;++mode)for(unsigned cpu=0;cpu<2;++cpu){
        int mapped=dev_wram_address(cpu,mode,0x03000123,4,&result);
        CHECK(mapped==(bases[mode][cpu]!=0));if(mapped)CHECK(result==bases[mode][cpu]+0x123);
        mapped=dev_wram_address(cpu,mode,0x037f8123,4,&result);
        CHECK(mapped==(bases[mode][cpu]!=0));
        if(mapped){uint32_t offset=mode==0?(cpu?0x8123:0x123):mode==3?0x123:0x123;CHECK(result==bases[mode][cpu]+offset);}
        CHECK(dev_wram_address(1,mode,0x03ff0123,4,&result) && result==0x03800123);
    }
    CHECK(dev_wram_address(0,0,0x03ff8123,4,&result) && result==0x03000123);
    CHECK(!dev_wram_address(0,3,0x03ff8123,4,&result));
    CHECK(dev_wram_address(1,3,0x037ffffc,4,&result) && result==0x03007ffc);
    CHECK(!dev_wram_address(1,3,0x037fffff,2,&result));
    CHECK(!dev_wram_address(1,0,0x03ffffff,2,&result));
    CHECK(!dev_wram_address(0,1,0x03003fff,2,&result));
    CHECK(!dev_wram_address(2,0,0x03000000,4,&result));
    CHECK(!dev_wram_address(0,4,0x03000000,4,&result));
    CHECK(!dev_wram_address(0,0,0x02000000,4,&result));
    puts("DEV_WRAM_PASS");printf("checks=%u\n",checks);return 0;
}
