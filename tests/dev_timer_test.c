#include "dev_timer.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"timer check failed line %d\n",__LINE__);exit(1);}}while(0)
static unsigned checks;
static void write_timer(DevTimer* s,unsigned cpu,unsigned ch,uint32_t value){CHECK(dev_timer_write(s,cpu,0x04000100+4*ch,4,value));}
static uint32_t read_timer(DevTimer* s,unsigned cpu,unsigned ch){uint32_t value=0;CHECK(dev_timer_read(s,cpu,0x04000100+4*ch,4,&value));return value;}
int main(void){
    DevTimer s;uint32_t irq,value;dev_timer_reset(&s);
    CHECK(!dev_timer_read(&s,0,0x04000101,2,&value));CHECK(!dev_timer_write(&s,2,0x04000100,4,0));
    write_timer(&s,0,0,0x1234);CHECK(read_timer(&s,0,0)==0); /* reload is not counter */
    CHECK(dev_timer_write(&s,0,0x04000102,2,0x80));CHECK(read_timer(&s,0,0)==0x00801234);
    CHECK(dev_timer_advance(&s,0,10,&irq) && !irq);CHECK(read_timer(&s,0,0)==0x0080123e);
    write_timer(&s,0,0,0x0080fffe);CHECK(read_timer(&s,0,0)==0x0080123e); /* running reload write */
    CHECK(dev_timer_write(&s,0,0x04000102,1,0));
    CHECK(dev_timer_advance(&s,0,100,&irq));CHECK(read_timer(&s,0,0)==0x123e);
    CHECK(dev_timer_write(&s,0,0x04000102,1,0xc0));CHECK(read_timer(&s,0,0)==0x00c0fffe);
    CHECK(dev_timer_advance(&s,0,101,&irq) && !irq);CHECK((read_timer(&s,0,0)&0xffff)==0xffff);
    CHECK(dev_timer_advance(&s,0,102,&irq) && irq==8);CHECK((read_timer(&s,0,0)&0xffff)==0xfffe);
    CHECK(dev_timer_advance(&s,0,111,&irq) && irq==8);CHECK((read_timer(&s,0,0)&0xffff)==0xffff);
    CHECK(!dev_timer_advance(&s,0,110,&irq));CHECK(s.last[0]==111);
    CHECK(read_timer(&s,1,0)==0); /* independent CPU bank/clock */
    const unsigned dividers[4]={1,64,256,1024};
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned pre=0;pre<4;++pre){
        dev_timer_reset(&s);write_timer(&s,cpu,0,((0x80u|pre)<<16)|7);
        CHECK(dev_timer_advance(&s,cpu,dividers[pre]-1,&irq) && !irq);
        CHECK((read_timer(&s,cpu,0)&0xffff)==7);
        CHECK(dev_timer_advance(&s,cpu,dividers[pre],&irq) && !irq);
        CHECK((read_timer(&s,cpu,0)&0xffff)==8);
        CHECK(dev_timer_advance(&s,cpu,dividers[pre]*5u+dividers[pre]/2,&irq) && !irq);
        CHECK((read_timer(&s,cpu,0)&0xffff)==12);
    }
    /* Four cascaded counters: periods2,3,4,5. 120 ticks overflow all four. */
    dev_timer_reset(&s);write_timer(&s,1,0,0x00c0fffe);write_timer(&s,1,1,0x00c7fffd);
    write_timer(&s,1,2,0x00c4fffc);write_timer(&s,1,3,0x00c4fffb);
    CHECK(dev_timer_advance(&s,1,119,&irq) && irq==0x38);
    for(unsigned ch=0;ch<4;++ch)CHECK((read_timer(&s,1,ch)&0xffff)==0xffff);
    CHECK(dev_timer_advance(&s,1,120,&irq) && irq==0x78);
    for(unsigned ch=0;ch<4;++ch)CHECK((read_timer(&s,1,ch)&0xffff)==0xfffeu - ch);
    /* Huge intervals finish arithmetically without wrap or per-tick loops. */
    dev_timer_reset(&s);write_timer(&s,0,0,0x00c0ffff);write_timer(&s,0,1,0x00c4ffff);
    CHECK(dev_timer_advance(&s,0,UINT64_MAX,&irq) && irq==0x18);
    CHECK((read_timer(&s,0,0)&0xffff)==0xffff && (read_timer(&s,0,1)&0xffff)==0xffff);
    dev_timer_reset(&s);CHECK(dev_timer_write(&s,0,0x04000100,1,0x34));
    CHECK(dev_timer_write(&s,0,0x04000101,1,0x12));CHECK(dev_timer_write(&s,0,0x04000102,2,0xffff));
    CHECK(read_timer(&s,0,0)==0x00c31234); /* timer0 cascade/reserved bits ignored */
    CHECK(dev_timer_write(&s,0,0x04000103,1,0xff));CHECK(read_timer(&s,0,0)==0x00c31234);
    puts("DEV_TIMER_PASS");printf("checks=%u\n",checks);return 0;
}
