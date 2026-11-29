#include "dev_card.h"
#include "dev_dma.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"card check failed line%d\n",__LINE__);exit(1);}}while(0)
static uint8_t rom[65536];
static int source(void* context,uint64_t a,uint8_t* b,size_t n){(void)context;if(a+n>sizeof(rom))return 0;memcpy(b,rom+(size_t)a,n);return 1;}
static uint32_t word(unsigned a){return (uint32_t)rom[a]|(uint32_t)rom[a+1]<<8|(uint32_t)rom[a+2]<<16|(uint32_t)rom[a+3]<<24;}
static void command(DevCard* s,unsigned cpu,unsigned cmd,uint32_t address){
    uint8_t b[8]={(uint8_t)cmd,(uint8_t)(address>>24),(uint8_t)(address>>16),(uint8_t)(address>>8),(uint8_t)address,0,0,0};
    for(unsigned i=0;i<8;++i)CHECK(dev_card_write(s,cpu,0x040001a8+i,1,b[i])==DEV_CARD_OK);
}
static uint32_t readreg(DevCard* s,unsigned cpu,uint32_t a){uint32_t v=0;CHECK(dev_card_read(s,cpu,a,4,&v)==DEV_CARD_OK);return v;}
int main(void){
    DevCard s;DevDma dma;DevDmaUnit unit;
    for(unsigned i=0;i<sizeof(rom);++i)rom[i]=(uint8_t)((i*37)^(i>>8)^(i>>12));
    dev_card_reset(&s);DevCardSource large={source,0,sizeof(rom),0x8000000};
    CHECK(dev_card_bind(&s,large)==DEV_CARD_OK && s.chip_id==0x7fc2);
    command(&s,0,0xb7,0x08000004);CHECK(dev_card_write(&s,0,0x040001a4,4,0xa7000000)==DEV_CARD_OK);
    CHECK(dev_card_advance(&s,60)==DEV_CARD_OK);CHECK(readreg(&s,0,0x04100010)==word(0x8004));
    for(unsigned cpu=0;cpu<2;++cpu){
        dev_card_reset(&s);DevCardSource provider={source,0,sizeof(rom),0x20000};CHECK(dev_card_bind(&s,provider)==DEV_CARD_OK);
        CHECK(dev_card_owner(&s,cpu)==DEV_CARD_OK);CHECK(dev_card_write(&s,cpu,0x040001a0,2,0xc000)==DEV_CARD_OK);
        command(&s,cpu,0xb7,0x8ffc);
        CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa1000000)==DEV_CARD_OK);
        CHECK(dev_card_owner(&s,cpu^1)==DEV_CARD_BUSY);
        CHECK(readreg(&s,cpu^1,0x040001a4)==0);
        CHECK(!dev_card_ready(&s,cpu));CHECK(dev_card_advance(&s,59)==DEV_CARD_OK);CHECK(!dev_card_ready(&s,cpu));
        CHECK(dev_card_advance(&s,60)==DEV_CARD_OK);CHECK(dev_card_ready(&s,cpu));
        CHECK((readreg(&s,cpu,0x040001a4)&0x80800000u)==0x80800000u);CHECK(dev_card_ready(&s,cpu));
        dev_dma_reset(&dma);
        CHECK(dev_dma_write(&dma,cpu,0x040000b0,4,0x04100010)==DEV_DMA_OK);
        CHECK(dev_dma_write(&dma,cpu,0x040000b4,4,0x02001000)==DEV_DMA_OK);
        uint32_t control=0x80000000u|0x04000000u|0x02000000u|0x01000000u|(cpu?2u<<28:5u<<27)|1;
        CHECK(dev_dma_write(&dma,cpu,0x040000b8,4,control)==DEV_DMA_OK);
        CHECK(!dev_dma_next(&dma,cpu,&unit));
        uint64_t clock=60;
        for(unsigned block=0;block<2;++block){
            for(unsigned i=0;i<128;++i){
                dev_dma_card_request(&dma,cpu,dev_card_ready(&s,cpu));CHECK(dev_dma_next(&dma,cpu,&unit));
                CHECK(unit.destination==0x02001000+4*(block*128+i));CHECK(unit.source==0x04100010 && unit.width==4);
                CHECK(!dev_card_irq(&s,cpu));uint32_t value=readreg(&s,cpu,unit.source);
                unsigned expected=block?0x9000+4*i:0x8000+((0xffc+4*i)&4095);
                CHECK(value==word(expected)); /* destination write precedes IRQ drain in runner */
                CHECK(dev_dma_complete(&dma,cpu,unit.channel)==0);CHECK(!dev_dma_next(&dma,cpu,&unit));
                CHECK((dma.channel[cpu][0].control&0x80000000u)!=0);
                if(i!=127){clock+=20;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);}
            }
            CHECK(dev_card_irq(&s,cpu)==(1u<<19));CHECK(!dev_card_irq(&s,cpu));CHECK(!(readreg(&s,cpu,0x040001a4)&0x80800000u));
            if(!block){command(&s,cpu,0xb7,0x9000);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa1000000)==DEV_CARD_OK);clock+=60;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);}
        }
        command(&s,cpu,0xb8,0);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa7000000)==DEV_CARD_OK);
        clock+=60;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);CHECK(readreg(&s,cpu,0x04100010)==s.chip_id);CHECK(dev_card_irq(&s,cpu)==1u<<19);
        command(&s,cpu,0xb7,4);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa7000000)==DEV_CARD_OK);
        clock+=60;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);CHECK(readreg(&s,cpu,0x04100010)==word(0x8004));(void)dev_card_irq(&s,cpu);
        command(&s,cpu,0xb7,0x20004);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa7000000)==DEV_CARD_OK);
        clock+=60;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);CHECK(readreg(&s,cpu,0x04100010)==word(0x8004));(void)dev_card_irq(&s,cpu);
        command(&s,cpu,0xb7,0x18000);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa7000000)==DEV_CARD_OK);
        clock+=60;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);CHECK(readreg(&s,cpu,0x04100010)==0xffffffffu);(void)dev_card_irq(&s,cpu);
        command(&s,cpu,0xb7,0x28000);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa7000000)==DEV_CARD_OK);
        clock+=60;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);CHECK(readreg(&s,cpu,0x04100010)==word(0x8000));(void)dev_card_irq(&s,cpu);
        command(&s,cpu,0xb8,0);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa0000000)==DEV_CARD_OK);
        clock+=39;CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);CHECK(!dev_card_irq(&s,cpu));
        CHECK(dev_card_advance(&s,++clock)==DEV_CARD_OK);CHECK(dev_card_irq(&s,cpu)==1u<<19);CHECK(!dev_card_ready(&s,cpu));
        CHECK(dev_card_advance(&s,clock-1)==DEV_CARD_CLOCK);
        command(&s,cpu,0x3c,0);CHECK(dev_card_write(&s,cpu,0x040001a4,4,0xa7000000)==DEV_CARD_COMMAND);
        CHECK(dev_card_write(&s,cpu,0x040001a2,1,0)==DEV_CARD_OK);
        CHECK(dev_card_write(&s,cpu,0x040001a0,2,0xa000)==DEV_CARD_OK);
        CHECK(dev_card_write(&s,cpu,0x040001a2,1,0)==DEV_CARD_MODE);
    }
    /* All block lengths, slow parallel clock, leading and per512-byte gaps.
     * No host time passes implicitly through a status poll or data read. */
    for(unsigned length=1;length<8;++length){
        dev_card_reset(&s);DevCardSource provider={source,0,sizeof(rom),0x20000};
        CHECK(dev_card_bind(&s,provider)==DEV_CARD_OK);command(&s,0,0xb7,0x8120);
        CHECK(dev_card_write(&s,0,0x040001a4,4,0xa8030007u|(length<<24))==DEV_CARD_OK);
        unsigned bytes=length==7?4:256u<<length;uint64_t clock=8u*(8+7+3+4);
        for(unsigned p=0;p<bytes;p+=4){
            CHECK(dev_card_advance(&s,clock-1)==DEV_CARD_OK);CHECK(!dev_card_ready(&s,0));
            CHECK(dev_card_advance(&s,clock)==DEV_CARD_OK);CHECK(dev_card_ready(&s,0));
            CHECK(readreg(&s,0,0x04100010)==word(0x8000+((0x120+p)&4095)));
            clock+=8u*(4+(((p+4)&511)?0:3));
        }
        CHECK(!s.busy && !s.ready && !dev_card_irq(&s,0));
    }
    printf("CARD_PASS checks=%u\n",checks);return 0;
}
