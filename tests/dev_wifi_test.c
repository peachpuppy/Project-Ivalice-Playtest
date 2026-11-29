#include "dev_wifi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static DevWifi s;
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"wifi check failed line %d\n",__LINE__);exit(1);}}while(0)
static void wr(unsigned o,uint16_t v){CHECK(dev_wifi_write(&s,1,0x04808000u+o,2,v)==DEV_WIFI_OK);}
static uint32_t rd(unsigned o){uint32_t v;CHECK(dev_wifi_read(&s,1,0x04808000u+o,2,&v)==DEV_WIFI_OK);return v;}
static void advance(uint64_t ticks){CHECK(dev_wifi_advance(&s,ticks)==DEV_WIFI_OK);}
/* dev_wifi_next_event: before the reported tick, one coarse advance equals many
 * small ones and no IRQ flag changes; at the tick, something may change. */
static void next_event_case(uint16_t interval,uint16_t count,uint16_t pre,uint16_t post,uint32_t compare,unsigned step){
    static DevWifi fine,coarse;
    dev_wifi_reset(&s);dev_wifi_power(&s,1);wr(0x36,0);wr(0xe8,1);wr(0x12,0xffff);
    wr(0x8c,interval);wr(0x11c,count);wr(0x110,pre);wr(0x134,post);
    wr(0xf0,(uint16_t)compare);wr(0xf2,(uint16_t)(compare>>16));wr(0xea,1);
    advance(1000);
    unsigned events=0;
    for(unsigned round=0;round<12;++round){
        const uint64_t next=dev_wifi_next_event(&s);
        CHECK(next>s.time && next<UINT64_MAX);
        fine=s;coarse=s;
        for(uint64_t t=s.time+step;t<next;t+=step)CHECK(dev_wifi_advance(&fine,t)==DEV_WIFI_OK);
        CHECK(dev_wifi_advance(&fine,next-1)==DEV_WIFI_OK);
        CHECK(dev_wifi_advance(&coarse,next-1)==DEV_WIFI_OK);
        CHECK(!memcmp(fine.io,coarse.io,sizeof(fine.io)) && !memcmp(fine.ram,coarse.ram,sizeof(fine.ram)) &&
              !memcmp(fine.bb,coarse.bb,sizeof(fine.bb)) && !memcmp(fine.rf,coarse.rf,sizeof(fine.rf)));
        CHECK(fine.time==coarse.time && fine.us_fraction==coarse.us_fraction && fine.bb_due==coarse.bb_due &&
              fine.rf_due==coarse.rf_due && fine.wake_due==coarse.wake_due && fine.irq_line==coarse.irq_line &&
              fine.irq_pending==coarse.irq_pending && fine.random==coarse.random);
        CHECK(fine.io[0x10/2]==s.io[0x10/2] && fine.io[0x134/2]==s.io[0x134/2] && !fine.irq_pending);
        s=coarse;advance(next);
        events+=s.io[0x10/2]!=fine.io[0x10/2] || s.io[0x134/2]!=fine.io[0x134/2] || s.io[0x11c/2]!=fine.io[0x11c/2];
        wr(0x10,0xffff);(void)dev_wifi_take_irq(&s);
    }
    CHECK(events>0);
    dev_wifi_power(&s,0);CHECK(dev_wifi_next_event(&s)==UINT64_MAX);
}
int main(void){
    dev_wifi_reset(&s);wr(0x18,0x1234);CHECK(rd(0)==0);dev_wifi_power(&s,1);CHECK(rd(0)==0xc340);CHECK(rd(0x18)==0);
    wr(0,0xffff);CHECK(rd(0)==0xc340);wr(0x28,0xffff);CHECK(rd(0x28)==15);
    wr(0xae,8);CHECK(rd(0xb0)==0x18);wr(0xac,8);CHECK(rd(0xb0)==0x10);
    uint32_t v=0;CHECK(dev_wifi_read(&s,0,0x04808000,2,&v)==DEV_WIFI_ACCESS);
    CHECK(dev_wifi_write(&s,1,0x04808019,2,0)==DEV_WIFI_ACCESS);
    wr(0x18,0x1234);CHECK(dev_wifi_write(&s,1,0x04808018,1,0)==DEV_WIFI_OK);CHECK(rd(0x18)==0x1234);
    CHECK(dev_wifi_read(&s,1,0x04808019,1,&v)==DEV_WIFI_OK && v==0x12);
    CHECK(dev_wifi_read(&s,1,0x04800018,2,&v)==DEV_WIFI_OK && v==0x1234);
    for(unsigned i=0;i<8192;i+=4){CHECK(dev_wifi_write(&s,1,0x04804000+i,4,i^0xaabbccdd)==DEV_WIFI_OK);}
    for(unsigned i=0;i<8192;i+=4){CHECK(dev_wifi_read(&s,1,0x0480c000+i,4,&v)==DEV_WIFI_OK && v==(i^0xaabbccdd));}
    wr(0x220,1);CHECK(dev_wifi_read(&s,1,0x04804000,2,&v)==DEV_WIFI_OK && !v);wr(0x220,0);
    CHECK(dev_wifi_write(&s,1,0x04804000,1,0)==DEV_WIFI_OK);CHECK(dev_wifi_read(&s,1,0x04804000,4,&v)==DEV_WIFI_OK && v==0xaabbccdd);
    wr(0x12,0x800);wr(0x36,0);wr(4,1);wr(0x3c,2);CHECK(rd(0x3c)==0x302);advance(66);CHECK(rd(0x3c)==0x302);
    advance(67);CHECK(rd(0x3c)==0);CHECK(rd(0x214)==1);CHECK(dev_wifi_take_irq(&s)==1u<<24);CHECK(!dev_wifi_take_irq(&s));
    wr(0x21c,0x800);CHECK(!dev_wifi_take_irq(&s));wr(0x10,0x800);wr(0x21c,0x800);CHECK(dev_wifi_take_irq(&s)==1u<<24);
    wr(0x168,0);wr(0x15a,0x57);wr(0x158,0x5001);CHECK(rd(0x15e)==1);
    CHECK(dev_wifi_write(&s,1,0x04808158,2,0x6001)==DEV_WIFI_BUSY);advance(101);CHECK(rd(0x15e)==0);
    wr(0x158,0x6001);advance(135);CHECK(rd(0x15c)==0x57);CHECK(rd(0x158)==0x57);
    wr(0x158,0x6000);advance(169);CHECK(rd(0x15c)==0x6d);
    wr(0x158,0x5000);advance(203);wr(0x158,0x6000);advance(237);CHECK(rd(0x15c)==0x6d);
    wr(0x17e,0x4321);wr(0x17c,5);CHECK(rd(0x180)==1);advance(271);CHECK(rd(0x180)==0);
    wr(0x17e,0x0300);wr(0x17c,6);advance(305);CHECK(rd(0x17e)==0x0321);
    CHECK(dev_wifi_write(&s,1,0x0480817c,2,2)==DEV_WIFI_COMMAND);
    wr(0xe8,1);wr(0x12,0x4000);wr(0x10,0xffff);wr(0xf0,0x400);wr(0xf2,0);wr(0xf4,0);wr(0xf6,0);wr(0xea,1);
    advance(33514287);CHECK(rd(0xf8)==0x4240);CHECK(rd(0xfa)==15);CHECK(dev_wifi_take_irq(&s)==1u<<24);
    CHECK(dev_wifi_advance(&s,0)==DEV_WIFI_CLOCK);
    wr(0x40,0x8001);CHECK(rd(0x3c)==0x200);CHECK(rd(0xb0)==0);wr(0x40,0x8000);CHECK(rd(0x3c)==0x300);wr(0x2d0,0);CHECK(rd(0x3c)==0);
    wr(0xa0,0x8000);CHECK(dev_wifi_write(&s,1,0x048080ae,2,1)==DEV_WIFI_PACKET);
    dev_wifi_power(&s,0);CHECK(rd(0)==0);dev_wifi_power(&s,1);CHECK(rd(0)==0xc340);
    uint8_t data[0x1d6]={0};CHECK(!dev_wifi_seed(&s,data,sizeof(data)));data[0x16]=3;data[0x3b]=0x88;data[0xa7]=0x99;
    CHECK(dev_wifi_seed(&s,data,sizeof(data)));CHECK(s.bb[1]==0x88 && s.bb[0]==0x6d && s.rf[3]==0x99);
    dev_wifi_reset(&s);dev_wifi_power(&s,1);wr(0x36,0);wr(0xe8,1);wr(0x134,2);wr(0x11c,2);wr(0x8c,4);
    advance(34319);CHECK(rd(0x134)==1 && rd(0x11c)==1 && !rd(0x10));
    advance(68637);CHECK(rd(0x134)==0 && rd(0x11c)==4 && rd(0x10)==0x2000);
    wr(0x10,0xffff);wr(0xea,3);CHECK(rd(0x10)==0x4000 && rd(0x134)==0xffff && rd(0xea)==1);
    wr(0xa4,0x8000);wr(0xb4,4);CHECK(rd(0xa4)==0);
    wr(0x3c,2);wr(4,1);wr(0x3c,2);advance(68704);
    wr(0xa8,0x8000);CHECK(dev_wifi_write(&s,1,0x048080ae,2,8)==DEV_WIFI_PACKET);
    next_event_case(4,2,0,2,0,7);          /* TU boundaries, beacon, post count */
    next_event_case(100,3,300,0,5000,13);  /* pre-beacon and compare crossings */
    next_event_case(1,1,0,0,0x30000,1);    /* every TU; 1-tick fine steps */
    dev_wifi_reset(&s);CHECK(dev_wifi_next_event(&s)==UINT64_MAX);
    /* Counter stopped: only the serial/wake deadlines remain. */
    dev_wifi_power(&s,1);wr(0xe8,0);
    {uint64_t want=UINT64_MAX;const uint64_t due[3]={s.bb_due,s.rf_due,s.wake_due};
     for(unsigned i=0;i<3;++i)if(due[i] && due[i]<want)want=due[i];
     CHECK(dev_wifi_next_event(&s)==want);}
    printf("PASS: %u authored offline WiFi checks\n",checks);return 0;
}
