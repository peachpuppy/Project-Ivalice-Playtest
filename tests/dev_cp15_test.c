#include "dev_cp15.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"CP15 check failed line %d\n",__LINE__);exit(1);}}while(0)
static unsigned checks;
static DevCp15 s;
static void put(uint32_t n,uint32_t m,uint32_t o,uint32_t v){CHECK(dev_cp15_write(&s,0,15,0,n,m,o,v)==DEV_CP15_OK);}
static uint32_t get(uint32_t n,uint32_t m,uint32_t o){uint32_t v=0;CHECK(dev_cp15_read(&s,0,15,0,n,m,o,&v)==DEV_CP15_OK);return v;}
static uint8_t* at(unsigned cpu,uint32_t a,DevAccess access){size_t span=0;return dev_cp15_resolve(&s,cpu,a,access,&span);}
int main(void){
    dev_cp15_reset(&s);CHECK(get(1,0,0)==0x2078);CHECK(get(9,1,0)==0x027c000a);CHECK(get(9,1,1)==0xc);
    CHECK(!at(0,0,DEV_FETCH));CHECK(!at(0,0x027c0000,DEV_DATA_READ));
    put(1,0,0,0x52078);CHECK(at(0,0,DEV_FETCH)==s.itcm);CHECK(at(0,0x027c0000,DEV_DATA_READ)==s.dtcm);
    CHECK(!at(0,0x027c0000,DEV_FETCH));CHECK(!at(1,0,DEV_DATA_WRITE));CHECK(!at(1,0x027c0000,DEV_DATA_READ));
    *at(0,4,DEV_DATA_WRITE)=0xa5;put(1,0,0,0x2078);CHECK(!at(0,4,DEV_FETCH));
    put(1,0,0,0x52078);CHECK(*at(0,4,DEV_FETCH)==0xa5);
    /* Moving DTCM preserves physical contents; the old location disappears. */
    *at(0,0x027c0004,DEV_DATA_WRITE)=0x42;put(9,1,0,0x0200000a);
    CHECK(!at(0,0x027c0004,DEV_DATA_READ));CHECK(*at(0,0x02000004,DEV_DATA_READ)==0x42);
    /* Both TCMs at zero: ITCM wins except load-mode reads use DTCM. */
    put(9,1,0,0xa);put(1,0,0,0xd2078);
    CHECK(!at(0,4,DEV_FETCH));CHECK(at(0,4,DEV_DATA_READ)==s.dtcm+4);
    uint8_t source=*at(0,4,DEV_DATA_READ);*at(0,4,DEV_DATA_WRITE)=source;
    CHECK(s.itcm[4]==0x42);put(1,0,0,0x52078);CHECK(*at(0,4,DEV_FETCH)==0x42);
    put(1,0,0,0xf2078);CHECK(!at(0,4,DEV_DATA_READ));CHECK(at(0,4,DEV_DATA_WRITE)==s.itcm+4);
    /* Mirror windows use fixed physical allocations, including 4GiB encoding. */
    put(9,1,1,0xe);put(1,0,0,0x42078);CHECK(at(0,32772,DEV_FETCH)==s.itcm+4);
    size_t length=0;CHECK(dev_cp15_resolve(&s,0,32767,DEV_DATA_WRITE,&length)==s.itcm+32767 && length==1);
    *at(0,32767,DEV_DATA_WRITE)=0x11;*at(0,32768,DEV_DATA_WRITE)=0x22;CHECK(s.itcm[32767]==0x11 && s.itcm[0]==0x22);
    put(9,1,1,0x2e);CHECK(at(0,0xffffffffu,DEV_FETCH)==s.itcm+32767);
    CHECK(dev_cp15_resolve(&s,0,0xffffffffu,DEV_FETCH,&length) && length==1);
    put(1,0,0,0x12078);put(9,1,0,0x2e);CHECK(at(0,0xffffffffu,DEV_DATA_READ)==s.dtcm+16383);
    put(9,1,0,0x02000006);CHECK(at(0,0x02000fff,DEV_DATA_READ));CHECK(!at(0,0x02001000,DEV_DATA_READ));
    CHECK(dev_cp15_write(&s,0,15,0,9,1,0,0x0200100a)==DEV_CP15_REGION);
    CHECK(dev_cp15_write(&s,0,15,0,9,1,1,0x1000c)==DEV_CP15_REGION);
    CHECK(dev_cp15_write(&s,0,15,0,9,1,1,0x30)==DEV_CP15_REGION);
    CHECK(dev_cp15_write(&s,0,15,0,9,1,1,0)==DEV_CP15_REGION);
    CHECK(dev_cp15_write(&s,0,15,0,1,0,0,0x20f8)==DEV_CP15_CONTROL);
    CHECK(dev_cp15_write(&s,0,15,0,1,0,0,0xa078)==DEV_CP15_CONTROL);
    CHECK(dev_cp15_write(&s,1,15,0,1,0,0,0)==DEV_CP15_UNKNOWN);
    CHECK(dev_cp15_write(&s,0,14,0,1,0,0,0)==DEV_CP15_UNKNOWN);
    CHECK(dev_cp15_write(&s,0,15,1,1,0,0,0)==DEV_CP15_UNKNOWN);
    CHECK(dev_cp15_write(&s,0,15,0,7,0,4,0)==DEV_CP15_WFI);
    CHECK(dev_cp15_write(&s,0,15,0,7,7,0,0)==DEV_CP15_UNKNOWN);
    put(7,5,0,0);put(7,10,4,0);put(2,0,1,0xff);CHECK(get(2,0,1)==0xff);
    put(3,0,0,0x55);CHECK(get(3,0,0)==0x55);put(5,0,0,0xe4e4);CHECK(get(5,0,0)==0xe4e4);
    CHECK(get(5,0,2)==0x32103210);put(5,0,2,0x76543210);CHECK(get(5,0,0)==0xe4e4);
    put(6,7,0,0x02000029);CHECK(get(6,7,0)==0x02000029 && get(6,7,1)==0x02000029);
    printf("DEV_CP15_PASS checks=%u\n",checks);return 0;
}
