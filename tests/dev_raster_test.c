#include "dev_raster.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"raster check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static DevRaster r;
static uint32_t read_reg(unsigned cpu,uint32_t a,unsigned n){uint32_t v;CHECK(dev_raster_read(&r,cpu,a,n,&v));return v;}
/* Compare against the distance from the old time to the next enabled edge.
 * Expressing each deadline as a distance also works near UINT64_MAX. */
static int reached(uint64_t old,uint64_t now,unsigned period,unsigned phase){
    unsigned pos=(unsigned)(old%period);
    unsigned distance=pos<phase?phase-pos:period-pos+phase;
    return now-old>=distance;
}
static void check_interval(uint64_t time){
    const uint64_t old=r.time;
    uint32_t irq[2]={UINT32_MAX,UINT32_MAX};
    CHECK(dev_raster_advance(&r,time,irq) && r.time==time);
    for(unsigned cpu=0;cpu<2;++cpu){
        unsigned ctl=r.control[cpu],target=(ctl>>8)|((ctl&0x80u)<<1);
        uint32_t expected=0;
        if((ctl&8u) && reached(old,time,560190,408960))expected|=1;
        if((ctl&16u) && reached(old,time,2130,cpu?1613:1606))expected|=2;
        if((ctl&32u) && target<263 && reached(old,time,560190,target*2130))expected|=4;
        CHECK(irq[cpu]==expected);
    }
}
static void check_irq_intervals(void){
    dev_raster_reset(&r);
    check_interval(1605);
    CHECK(dev_raster_write(&r,0,0x04000004,1,0x10)); /* Enable just before ARM9 HBlank. */
    check_interval(1606);
    check_interval(1606);
    check_interval(1612);
    CHECK(dev_raster_write(&r,1,0x04000004,1,0x10));
    check_interval(1613);
    check_interval(2129);
    CHECK(dev_raster_write(&r,0,0x04000004,2,0x0120)); /* Match line 1. */
    check_interval(2130);
    check_interval(2131);
    uint32_t random=0x7b11a513u;
    for(unsigned i=0;i<16000;++i){
        random=random*1664525u+1013904223u;
        if(i%7==0)CHECK(dev_raster_write(&r,i&1u,0x04000004,2,random>>16));
        /* Fine scheduler steps interspersed with multi-frame jumps. */
        uint32_t step=(i%37==0)?random%2000000u:random%65u;
        check_interval(r.time+step);
    }
    CHECK(dev_raster_write(&r,0,0x04000004,2,0x0038));
    CHECK(dev_raster_write(&r,1,0x04000004,2,0xffb8)); /* VCount target 511. */
    check_interval(UINT64_MAX-4300);
    while(r.time<UINT64_MAX)check_interval(r.time+1);
    check_interval(UINT64_MAX);
    uint32_t irq[2]={7,9};
    CHECK(!dev_raster_advance(&r,UINT64_MAX-1,irq) && irq[0]==7 && irq[1]==9);
    CHECK(!dev_raster_advance(&r,UINT64_MAX,NULL) && r.time==UINT64_MAX);
}
int main(void){
    uint32_t irq[2],v;dev_raster_reset(&r);CHECK(read_reg(0,0x04000004,4)==4);
    CHECK(dev_raster_write(&r,0,0x04000004,2,0xffff));CHECK(read_reg(0,0x04000004,2)==0xffb8);
    CHECK(read_reg(1,0x04000004,2)==4);
    CHECK(dev_raster_write(&r,0,0x04000004,2,0x80|0x0600|0x38)); /* compare262 */
    CHECK(dev_raster_write(&r,1,0x04000004,2,0x0100|0x38)); /* compare1 */
    for(unsigned line=0;line<263;++line){
        uint64_t start=(uint64_t)line*2130;
        CHECK(dev_raster_advance(&r,start,irq));
        CHECK((irq[0]&5u)==((line==192?1u:0u)|(line==262?4u:0u)));
        CHECK((irq[1]&5u)==((line==192?1u:0u)|(line==1?4u:0u)));
        for(unsigned c=0;c<2;++c){
            CHECK(read_reg(c,0x04000006,2)==line);
            CHECK((read_reg(c,0x04000004,2)&7u)==((line>=192 && line<262?1u:0u)|(line==(c?1u:262u)?4u:0u)));
        }
        CHECK(dev_raster_advance(&r,start+1605,irq));CHECK(!irq[0] && !irq[1]);
        CHECK(dev_raster_advance(&r,start+1606,irq));CHECK(irq[0]==2 && !irq[1]);
        CHECK((read_reg(0,0x04000004,1)&2u) && !(read_reg(1,0x04000004,1)&2u));
        CHECK(dev_raster_advance(&r,start+1613,irq));CHECK(!irq[0] && irq[1]==2);
        CHECK(read_reg(1,0x04000004,1)&2u);
    }
    CHECK(dev_raster_advance(&r,2130u*263u,irq));CHECK(read_reg(0,0x04000006,2)==0);
    CHECK(dev_raster_advance(&r,UINT64_MAX,irq));CHECK(irq[0]==7 && irq[1]==7);
    CHECK(!dev_raster_advance(&r,UINT64_MAX-1,irq));
    dev_raster_reset(&r);CHECK(dev_raster_write(&r,0,0x04000005,1,1));CHECK(read_reg(0,0x04000004,2)==0x100);
    CHECK(dev_raster_write(&r,0,0x04000004,1,0x20));CHECK(read_reg(0,0x04000004,2)==0x120);
    CHECK(dev_raster_advance(&r,2130,irq) && irq[0]==4 && !irq[1]);
    CHECK(read_reg(0,0x04000004,4)==0x00010124);
    CHECK(dev_raster_advance(&r,2131,irq) && !irq[0] && !irq[1]);
    CHECK(!dev_raster_write(&r,0,0x04000006,2,202));CHECK(!dev_raster_write(&r,0,0x04000004,4,0));
    CHECK(!dev_raster_read(&r,2,0x04000004,2,&v));CHECK(!dev_raster_read(&r,0,0x04000005,2,&v));
    CHECK(!dev_raster_read(&r,0,0x04000008,2,&v));CHECK(!dev_raster_write(&r,0,0x04000004,8,0));
    check_irq_intervals();
    printf("PASS: %u authored raster checks\n",checks);return 0;
}
