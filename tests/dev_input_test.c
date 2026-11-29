#include "dev_input.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"input check failed line %d\n",__LINE__);exit(1);}}while(0)
static DevInput s;
static uint32_t read_reg(unsigned cpu,uint32_t a,unsigned n){uint32_t v;CHECK(dev_input_read(&s,cpu,a,n,&v));return v;}
int main(void){
    dev_input_reset(&s);
    for(unsigned c=0;c<2;++c){
        CHECK(read_reg(c,0x04000130,4)==0x3ff);
        CHECK(dev_input_write(&s,c,0x04000130,2,0));CHECK(read_reg(c,0x04000130,2)==0x3ff);
        CHECK(dev_input_write(&s,c,0x04000130,4,UINT32_MAX));CHECK(read_reg(c,0x04000130,4)==0xc3ff03ff);
        CHECK(dev_input_write(&s,c,0x04000133,1,0));CHECK(read_reg(c,0x04000132,2)==0xff);
        CHECK(dev_input_write(&s,c,0x04000132,1,0));CHECK(read_reg(c,0x04000132,2)==0);
    }
    CHECK(read_reg(1,0x04000134,4)==0x007f8000);
    CHECK(dev_input_write(&s,1,0x04000134,4,UINT32_MAX));CHECK(read_reg(1,0x04000134,4)==0x007fc1ff);
    CHECK(dev_input_write(&s,1,0x04000135,1,0x80));CHECK(read_reg(1,0x04000134,2)==0x80ff);
    CHECK(dev_input_write(&s,1,0x04000134,1,0));CHECK(read_reg(1,0x04000134,2)==0x8000);
    CHECK(dev_input_write(&s,1,0x04000136,2,0));CHECK(read_reg(1,0x04000136,2)==0x7f);
    uint32_t v;CHECK(!dev_input_read(&s,0,0x04000134,2,&v));CHECK(!dev_input_write(&s,0,0x04000134,2,0));
    CHECK(!dev_input_read(&s,2,0x04000130,2,&v));CHECK(!dev_input_read(&s,1,0x04000131,2,&v));
    CHECK(!dev_input_write(&s,1,0x04000138,2,0));CHECK(!dev_input_address(0x04000138));
    dev_input_reset(&s);uint32_t irq[2];
    for(uint32_t buttons=0;buttons<4096;++buttons){
        CHECK(dev_input_set_buttons(&s,buttons,irq));CHECK(!irq[0] && !irq[1]);
        for(unsigned cpu=0;cpu<2;++cpu){
            CHECK(read_reg(cpu,0x04000130,2)==(0x3ffu&~buttons));
            CHECK(read_reg(cpu,0x04000130,1)==(0xffu&~buttons));
            CHECK(read_reg(cpu,0x04000131,1)==((0x3ffu&~buttons)>>8));
        }
        CHECK(read_reg(1,0x04000136,2)==(0x7fu&~(buttons>>10)));
    }
    dev_input_reset(&s);
    CHECK(dev_input_write(&s,0,0x04000132,2,0x4008)); // Start, OR
    CHECK(dev_input_write(&s,1,0x04000132,2,0xc003)); // A+B, AND
    CHECK(dev_input_set_buttons(&s,DEV_BUTTON_START,irq));CHECK(irq[0]==(1u<<12) && !irq[1]);
    CHECK(dev_input_set_buttons(&s,DEV_BUTTON_START,irq));CHECK(!irq[0] && !irq[1]);
    CHECK(dev_input_set_buttons(&s,DEV_BUTTON_A,irq));CHECK(!irq[0] && !irq[1]);
    CHECK(dev_input_set_buttons(&s,DEV_BUTTON_A|DEV_BUTTON_B,irq));CHECK(!irq[0] && irq[1]==(1u<<12));
    CHECK(dev_input_set_buttons(&s,DEV_BUTTON_B,irq));CHECK(!irq[0] && !irq[1]);
    CHECK(dev_input_set_buttons(&s,DEV_BUTTON_A|DEV_BUTTON_B,irq));CHECK(!irq[0] && irq[1]==(1u<<12));
    CHECK(dev_input_set_buttons(&s,DEV_BUTTON_X|DEV_BUTTON_Y,irq));CHECK(!irq[0] && !irq[1]);
    s.pen_irq_low=1;
    CHECK(read_reg(1,0x04000136,2)==0x3c);
    CHECK(read_reg(1,0x04000136,1)==0x3c && read_reg(1,0x04000137,1)==0);
    CHECK(read_reg(1,0x04000134,4)==0x003c8000);
    CHECK(read_reg(0,0x04000130,2)==0x3ff);
    CHECK(dev_input_set_buttons(&s,0,irq));CHECK(!irq[0] && !irq[1]);
    CHECK(read_reg(1,0x04000136,2)==0x3f);
    s.pen_irq_low=0;CHECK(read_reg(1,0x04000136,2)==0x7f);
    uint16_t old=s.buttons;irq[0]=irq[1]=0x55;
    CHECK(!dev_input_set_buttons(&s,0x1000,irq));CHECK(s.buttons==old && irq[0]==0x55 && irq[1]==0x55);
    CHECK(!dev_input_set_buttons(NULL,0,irq));CHECK(!dev_input_set_buttons(&s,0,NULL));
    printf("PASS: %u authored input checks\n",checks);return 0;
}
