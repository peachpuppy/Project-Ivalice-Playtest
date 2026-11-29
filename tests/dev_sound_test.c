#include "dev_sound.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"sound check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static DevSound s;
static void write_reg(uint32_t a,unsigned n,uint32_t v){CHECK(dev_sound_write(&s,1,a,n,v)==DEV_SOUND_OK);}
static uint32_t read_reg(uint32_t a,unsigned n){uint32_t v;CHECK(dev_sound_read(&s,1,a,n,&v)==DEV_SOUND_OK);return v;}
int main(void){
    dev_sound_reset(&s);CHECK(read_reg(0x04000500,4)==0);CHECK(read_reg(0x04000504,4)==0x200);CHECK(read_reg(0x04000304,4)==1);
    for(unsigned c=0;c<16;++c){uint32_t base=0x04000400+16*c;
        write_reg(base,4,0x7fffffffu);CHECK(read_reg(base,4)==0x7f7f837f);
        CHECK(dev_sound_write(&s,1,base+3,1,0xff)==DEV_SOUND_OK);CHECK(read_reg(base,4)==0xff7f837f);
        write_reg(base+4,4,UINT32_MAX);CHECK(s.registers[c*4+1]==0x07fffffc);CHECK(read_reg(base+4,4)==0);
        write_reg(base+8,4,0xaabbccdd);CHECK(s.registers[c*4+2]==0xaabbccdd);CHECK(read_reg(base+8,4)==0);
        write_reg(base+0xa,2,0x1234);CHECK(s.registers[c*4+2]==0x1234ccdd);
        write_reg(base+0xc,4,UINT32_MAX);CHECK(s.registers[c*4+3]==0x003fffff);CHECK(read_reg(base+0xc,4)==0);
        write_reg(base+1,1,0);CHECK(read_reg(base,4)==0xff7f007f);
        write_reg(base,4,0);CHECK(read_reg(base,4)==0);
    }
    write_reg(0x04000500,4,UINT32_MAX);CHECK(read_reg(0x04000500,4)==0xbf7f);
    CHECK(read_reg(0x04000501,1)==0xbf);write_reg(0x04000501,1,0);CHECK(read_reg(0x04000500,2)==0x7f);
    write_reg(0x04000502,2,0xffff);CHECK(read_reg(0x04000502,2)==0);
    write_reg(0x04000504,4,UINT32_MAX);CHECK(read_reg(0x04000504,4)==0x3ff);
    write_reg(0x04000505,1,0);CHECK(read_reg(0x04000504,2)==0xff);
    write_reg(0x04000508,4,0x7f7f);CHECK(read_reg(0x04000508,4)==0x0f0f);
    CHECK(dev_sound_write(&s,1,0x04000508,4,0x80)==DEV_SOUND_OK);CHECK(read_reg(0x04000508,4)==0x80);
    CHECK(dev_sound_write(&s,1,0x04000509,1,0x80)==DEV_SOUND_OK);CHECK(read_reg(0x04000508,4)==0x8080);
    for(unsigned c=0;c<2;++c){uint32_t a=0x04000510+8*c;
        write_reg(a,4,UINT32_MAX);CHECK(read_reg(a,4)==0x07fffffc);
        write_reg(a+4,4,UINT32_MAX);CHECK(s.registers[(a+4-0x04000400)/4]==0xffff);CHECK(read_reg(a+4,4)==0);
    }
    write_reg(0x0400050c,4,UINT32_MAX);CHECK(read_reg(0x0400050c,4)==0);
    write_reg(0x04000304,4,UINT32_MAX);CHECK(read_reg(0x04000304,4)==3);
    write_reg(0x04000304,1,0);CHECK(read_reg(0x04000304,4)==0);
    uint32_t v;CHECK(!dev_sound_address(0x04000520));CHECK(!dev_sound_address(0x04000308));
    CHECK(dev_sound_write(&s,0,0x04000500,4,0)==DEV_SOUND_ACCESS);CHECK(dev_sound_read(&s,0,0x04000500,4,&v)==DEV_SOUND_ACCESS);
    CHECK(dev_sound_write(&s,1,0x04000501,2,0)==DEV_SOUND_ACCESS);CHECK(dev_sound_read(&s,1,0x04000500,8,&v)==DEV_SOUND_ACCESS);
    dev_sound_reset(&s);CHECK(read_reg(0x04000500,4)==0 && read_reg(0x04000504,4)==0x200 && read_reg(0x04000304,4)==1);
    printf("PASS: %u authored sound checks\n",checks);return 0;
}
