#include "dev_dma.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"DMA check failed line %d\n",__LINE__);exit(1);}}while(0)
static unsigned checks;
static uint32_t reg(unsigned ch,unsigned field){return 0x040000b0+12*ch+4*field;}
static void write_reg(DevDma* d,unsigned cpu,unsigned ch,unsigned field,uint32_t value){CHECK(dev_dma_write(d,cpu,reg(ch,field),4,value)==DEV_DMA_OK);}
static uint32_t read_reg(DevDma* d,unsigned cpu,unsigned ch,unsigned field){uint32_t value=0;CHECK(dev_dma_read(d,cpu,reg(ch,field),4,&value)==DEV_DMA_OK);return value;}
static void check_running_channels(const DevDma* d,unsigned expected){
    unsigned flags=0;
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned ch=0;ch<4;++ch){
        const DevDmaChannel* channel=&d->channel[cpu][ch];
        CHECK(channel->running==(channel->control>>31));
        flags|=channel->running<<(cpu*4+ch);
    }
    CHECK(flags==expected && d->running_channels==flags);
}
static void running_channels_test(void){
    DevDma d;DevDmaUnit unit;
    for(unsigned mask=0;mask<256;++mask){
        dev_dma_reset(&d);check_running_channels(&d,0);
        for(unsigned i=0;i<8;++i)if(mask&(1u<<i))write_reg(&d,i/4,i%4,2,0x80000002u);
        check_running_channels(&d,mask);
        unsigned left=mask;
        for(unsigned i=0;i<8;++i)if(mask&(1u<<i)){
            unsigned cpu=i/4,ch=i%4;
            CHECK(dev_dma_next(&d,cpu,&unit) && unit.channel==ch);
            CHECK(!dev_dma_complete(&d,cpu,ch));
            check_running_channels(&d,left);
            if(i&1u)write_reg(&d,cpu,ch,2,0);
            else CHECK(!dev_dma_complete(&d,cpu,ch));
            left&=~(1u<<i);check_running_channels(&d,left);
        }
    }
    /* With ARM7 idle, its turn can still latch an ARM9 geometry burst.
     * A later not-ready level leaves that burst pending for ARM9. */
    write_reg(&d,0,2,2,0xfc400001u);
    check_running_channels(&d,1u<<2);CHECK(!dev_dma_next(&d,0,&unit));
    dev_dma_geometry_request(&d,1);CHECK(!dev_dma_next(&d,1,&unit));
    dev_dma_geometry_request(&d,0);CHECK(dev_dma_next(&d,0,&unit) && unit.channel==2);
    CHECK(dev_dma_complete(&d,0,2)==(1u<<10));check_running_channels(&d,0);
    /* A repeating card channel remains armed between requests. A failed
     * enable on the other CPU and an enabled rewrite preserve that state. */
    write_reg(&d,1,3,2,0xa2000001u);
    CHECK(!dev_dma_next(&d,1,&unit));check_running_channels(&d,1u<<7);
    dev_dma_card_request(&d,1,1);CHECK(dev_dma_next(&d,1,&unit) && unit.channel==3);
    CHECK(!dev_dma_complete(&d,1,3));CHECK(!dev_dma_next(&d,1,&unit));
    CHECK(dev_dma_write(&d,0,reg(0,2),4,0x98000001u)==DEV_DMA_TRIGGER);
    CHECK(dev_dma_write(&d,0,reg(0,2),4,0x81800001u)==DEV_DMA_SOURCE_MODE);
    write_reg(&d,1,3,2,0xa2000003u);check_running_channels(&d,1u<<7);
    dev_dma_reset(&d);check_running_channels(&d,0);
}
static void vblank_reprogram_test(void){
    for(unsigned cpu=0;cpu<2;++cpu){
        DevDma d;DevDmaUnit unit;
        const unsigned ch=3;
        const uint32_t source=0x02000000u,a=0x02004000u,b=0x02008000u;
        const uint32_t timing=cpu?1u<<28:1u<<27;
        dev_dma_reset(&d);
        write_reg(&d,cpu,ch,0,source);
        write_reg(&d,cpu,ch,1,a);
        write_reg(&d,cpu,ch,2,0xc6600002u|timing);
        dev_dma_vblank(&d);
        for(unsigned i=0;i<2;++i){
            CHECK(dev_dma_next(&d,cpu,&unit) && unit.width==4 && unit.channel==ch);
            CHECK(unit.source==source+4*i && unit.destination==a+4*i);
            CHECK(dev_dma_complete(&d,cpu,ch)==(i?1u<<(8+ch):0u));
        }
        /* Update only the programmed registers between edges. Enable stays high. */
        CHECK(dev_dma_write(&d,cpu,reg(ch,2),2,1)==DEV_DMA_OK);
        write_reg(&d,cpu,ch,1,b);
        write_reg(&d,cpu,ch,0,source+0x100u);
        CHECK(!dev_dma_next(&d,cpu,&unit));
        dev_dma_vblank(&d);
        CHECK(dev_dma_next(&d,cpu,&unit) && unit.width==4 && unit.channel==ch);
        CHECK(unit.destination==b && unit.source==source+8u);
        CHECK(dev_dma_complete(&d,cpu,ch)==(1u<<(8+ch)));
        CHECK(!dev_dma_next(&d,cpu,&unit) && d.units[cpu]==3);
    }
}
static void vblank_dma_test(void){
    DevDma d;DevDmaUnit unit;dev_dma_reset(&d);
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned ch=0;ch<4;++ch){
        /* Repeat two words, increment source, reload destination, signal IRQ. */
        unsigned timing=cpu?1u<<28:1u<<27;
        write_reg(&d,cpu,ch,0,0x02000000u);
        write_reg(&d,cpu,ch,1,0x02004000u);
        write_reg(&d,cpu,ch,2,0xc6600002u|timing);
        CHECK(!dev_dma_next(&d,cpu,&unit));
    }
    for(unsigned frame=0;frame<2;++frame){
        dev_dma_vblank(&d);
        for(unsigned cpu=0;cpu<2;++cpu){
            for(unsigned ch=0;ch<4;++ch)for(unsigned i=0;i<2;++i){
                CHECK(dev_dma_next(&d,cpu,&unit) && unit.channel==ch && unit.width==4);
                CHECK(unit.source==0x02000000u+8*frame+4*i && unit.destination==0x02004000u+4*i);
                CHECK(dev_dma_complete(&d,cpu,ch)==(i?1u<<(8+ch):0u));
            }
            CHECK(!dev_dma_next(&d,cpu,&unit));
        }
    }
    dev_dma_reset(&d);write_reg(&d,0,1,2,0x8a000003);
    dev_dma_vblank(&d);CHECK(dev_dma_next(&d,0,&unit) && unit.width==2);
    CHECK(!dev_dma_complete(&d,0,1));dev_dma_vblank(&d);
    CHECK(!dev_dma_complete(&d,0,1));CHECK(!dev_dma_complete(&d,0,1));
    CHECK(!dev_dma_next(&d,0,&unit));
    dev_dma_vblank(&d);write_reg(&d,0,1,2,0);write_reg(&d,0,1,2,0x88000001);
    CHECK(!dev_dma_next(&d,0,&unit));dev_dma_vblank(&d);
    CHECK(dev_dma_next(&d,0,&unit));CHECK(!dev_dma_complete(&d,0,1));
    check_running_channels(&d,0);
}
static void inert_unit_test(void){
    /* cpu, source, destination, width, nothing moves */
    static const struct {unsigned cpu;uint32_t source,destination;unsigned width,inert;} rows[]={
        {1,0,0,2,1},{1,0,0,4,1},{1,0x3ffe,0x3ffe,2,1},{1,0x3ffc,0,4,1},
        {1,0x4000,0,2,0},{1,0,0x4000,2,0},{1,0x3ffe,0,4,0},{1,0,0x3ffe,4,0},
        {1,0,0x02000000,2,0},{1,0x02000000,0,2,0},{1,0x01fffffe,0x01fffffe,2,0},{1,0x04000000,0,4,0},
        {0,0,0,2,1},{0,0x01fffffc,0x01fffffc,4,1},{0,0x02000000,0,2,0},{0,0,0x02000000,2,0}};
    for(unsigned i=0;i<sizeof(rows)/sizeof(rows[0]);++i){
        const DevDmaUnit unit={rows[i].source,rows[i].destination,0,rows[i].width};
        CHECK((dev_dma_unit_inert(rows[i].cpu,&unit)!=0)==(rows[i].inert!=0));
    }
    /* The transfer that ends a DMA0 stop: one fixed halfword, at once, without IRQ. */
    DevDma d;DevDmaUnit unit;dev_dma_reset(&d);
    write_reg(&d,1,0,0,0);write_reg(&d,1,0,1,0);write_reg(&d,1,0,2,0x81400001u);
    CHECK(dev_dma_next(&d,1,&unit) && dev_dma_unit_inert(1,&unit));
    CHECK(!dev_dma_complete(&d,1,0) && read_reg(&d,1,0,2)==0x01400001u && !dev_dma_next(&d,1,&unit));
    check_running_channels(&d,0);
}
int main(void){
    inert_unit_test();
    vblank_reprogram_test();
    vblank_dma_test();
    running_channels_test();
    DevDma d;DevDmaUnit u;uint32_t value=0;dev_dma_reset(&d);
    CHECK(!dev_dma_next(&d,0,&u) && !dev_dma_next(&d,1,&u));
    CHECK(dev_dma_read(&d,0,0x040000b1,2,&value)==DEV_DMA_ACCESS);
    CHECK(dev_dma_write(&d,1,0x040000e0,4,1)==DEV_DMA_ACCESS);
    CHECK(dev_dma_write(&d,0,0x040000ef,1,0xaa)==DEV_DMA_OK);
    CHECK(dev_dma_write(&d,0,0x040000ec,2,0x1234)==DEV_DMA_OK);
    CHECK(dev_dma_read(&d,0,0x040000ec,4,&value)==DEV_DMA_OK && value==0xaa001234);
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned ch=0;ch<4;++ch){
        dev_dma_reset(&d);write_reg(&d,cpu,ch,0,0xffffffff);write_reg(&d,cpu,ch,1,0xffffffff);
        CHECK(read_reg(&d,cpu,ch,0)==(cpu && ch==0?0x07fffffeu:0x0ffffffeu));
        CHECK(read_reg(&d,cpu,ch,1)==(cpu && ch<3?0x07fffffeu:0x0ffffffeu));
        write_reg(&d,cpu,ch,2,0x84000000);
        CHECK(d.channel[cpu][ch].remaining==(!cpu?0x200000u:ch==3?0x10000u:0x4000u));
        CHECK(dev_dma_next(&d,cpu,&u) && u.width==4 && !(u.source&3) && !(u.destination&3));
        CHECK(!dev_dma_next(&d,1-cpu,&u));
        write_reg(&d,cpu,ch,2,0);CHECK(!dev_dma_next(&d,cpu,&u));
    }
    /* Halfword CNT writes retain ARM9's upper count bits; ARM7 masks them. */
    for(unsigned cpu=0;cpu<2;++cpu){
        dev_dma_reset(&d);CHECK(dev_dma_write(&d,cpu,reg(0,2),2,0x2345)==DEV_DMA_OK);
        CHECK(dev_dma_write(&d,cpu,reg(0,2)+2,2,0x8001)==DEV_DMA_OK);
        CHECK(d.channel[cpu][0].remaining==(cpu?0x2345u:0x12345u));
        CHECK(dev_dma_read(&d,cpu,reg(0,2)+2,2,&value)==DEV_DMA_OK && value==(cpu?0x8000u:0x8001u));
    }
    /* Unit order, all legal cursor modes, IRQ, and fixed programmed readback. */
    for(unsigned width=2;width<=4;width+=2)for(unsigned src=0;src<3;++src)for(unsigned dst=0;dst<4;++dst){
        dev_dma_reset(&d);write_reg(&d,0,2,0,0x02000103);write_reg(&d,0,2,1,0x02000203);
        write_reg(&d,0,2,2,0xc2000003u|(width==4?0x04000000u:0)|(src<<23)|(dst<<21));
        for(unsigned i=0;i<3;++i){
            CHECK(dev_dma_next(&d,0,&u) && u.channel==2 && u.width==width);
            CHECK(u.source==(0x02000102u&~(width-1))+(src==2?0:src==1?0u-i*width:i*width));
            CHECK(u.destination==(0x02000202u&~(width-1))+(dst==2?0:dst==1?0u-i*width:i*width));
            CHECK(dev_dma_complete(&d,0,2)==(i==2?0x400u:0));
        }
        CHECK(!dev_dma_next(&d,0,&u) && d.units[0]==3);
        CHECK(read_reg(&d,0,2,0)==0x02000102 && read_reg(&d,0,2,1)==0x02000202);
        CHECK(!(read_reg(&d,0,2,2)&0x80000000u));
    }
    dev_dma_reset(&d);write_reg(&d,0,3,2,0x80000002);write_reg(&d,0,0,2,0x80000001);
    CHECK(dev_dma_next(&d,0,&u) && u.channel==0);CHECK(dev_dma_complete(&d,0,0)==0);
    CHECK(dev_dma_next(&d,0,&u) && u.channel==3);
    /* Rewriting an enabled control does not latch cursors again. */
    write_reg(&d,0,3,0,0x02001000);write_reg(&d,0,3,2,0x80000005);
    CHECK(d.channel[0][3].remaining==2 && d.channel[0][3].current_source==0);
    write_reg(&d,0,3,2,0);write_reg(&d,0,3,2,0x80000001);
    CHECK(dev_dma_next(&d,0,&u) && u.source==0x02001000);
    dev_dma_reset(&d);
    CHECK(dev_dma_write(&d,0,reg(0,2),4,0x98000001)==DEV_DMA_TRIGGER);
    CHECK(read_reg(&d,0,0,2)==0 && !dev_dma_next(&d,0,&u));
    CHECK(dev_dma_write(&d,1,reg(0,2),4,0xb0000001)==DEV_DMA_TRIGGER);
    CHECK(dev_dma_write(&d,0,reg(0,2),4,0x81800001)==DEV_DMA_SOURCE_MODE);
    CHECK(read_reg(&d,0,0,2)==0 && !dev_dma_next(&d,0,&u));
    write_reg(&d,1,0,2,0x0801c000);CHECK(read_reg(&d,1,0,2)==0);
    /* Card requests are a level, including an already-ready word at enable.
     * Repeated count reload and destination reload are separate choices. */
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned mode=0;mode<4;++mode){
        dev_dma_reset(&d);dev_dma_card_request(&d,cpu,1);
        write_reg(&d,cpu,0,0,0x04100010);write_reg(&d,cpu,0,1,0x02001000);
        write_reg(&d,cpu,0,2,0xc7000002u|(cpu?2u<<28:5u<<27)|(mode<<21));
        for(unsigned i=0;i<6;++i){
            if(i){CHECK(!dev_dma_next(&d,cpu,&u));}
            dev_dma_card_request(&d,cpu,1);
            CHECK(dev_dma_next(&d,cpu,&u) && u.source==0x04100010);
            uint32_t expected=mode==0?0x02001000+4*i:mode==1?0x02001000-4*i:mode==2?0x02001000:0x02001000+4*(i&1);
            CHECK(u.destination==expected);
            CHECK(dev_dma_complete(&d,cpu,0)==((i&1)?1u<<8:0));
            CHECK(d.channel[cpu][0].control&0x80000000u);
        }
        write_reg(&d,cpu,0,2,0);dev_dma_card_request(&d,cpu,1);CHECK(!dev_dma_next(&d,cpu,&u));
    }
    dev_dma_reset(&d);write_reg(&d,0,0,0,0x02001000);write_reg(&d,0,0,1,0x04000400);
    write_reg(&d,0,0,2,0xfc400000|230);CHECK(!dev_dma_next(&d,0,&u));
    for(unsigned i=0;i<230;++i){
        if(i%112==0){CHECK(!dev_dma_next(&d,0,&u));dev_dma_geometry_request(&d,1);}
        CHECK(dev_dma_next(&d,0,&u) && u.source==0x02001000+4*i && u.destination==0x04000400);
        CHECK(dev_dma_complete(&d,0,0)==(i==229?1u<<8:0));
    }
    CHECK(!dev_dma_next(&d,0,&u) && !(d.channel[0][0].control&0x80000000u));
    puts("DEV_DMA_PASS");printf("checks=%u\n",checks);return 0;
}
