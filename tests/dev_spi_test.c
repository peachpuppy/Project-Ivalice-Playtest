#include "dev_spi.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"SPI check failed line %d\n",__LINE__);exit(1);}}while(0)
static unsigned checks;
static void control(DevSpi* s,uint32_t value){CHECK(dev_spi_write(s,1,0x040001c0,2,value)==DEV_SPI_OK);}
static uint32_t read_reg(DevSpi* s,uint32_t address,unsigned width){uint32_t value=0;CHECK(dev_spi_read(s,1,address,width,&value)==DEV_SPI_OK);return value;}
static void transfer(DevSpi* s,uint8_t tx,uint8_t rx,unsigned ticks,uint32_t expected_irq){
    uint64_t before=s->time;uint32_t irq=0;
    CHECK(dev_spi_write(s,1,0x040001c2,2,tx)==DEV_SPI_OK);
    CHECK(read_reg(s,0x040001c0,2)&0x80u);
    CHECK(dev_spi_advance(s,before+ticks-1,&irq)==DEV_SPI_OK && !irq && (read_reg(s,0x040001c0,2)&0x80u));
    CHECK(dev_spi_advance(s,before+ticks,&irq)==DEV_SPI_OK && irq==expected_irq);
    CHECK(!(read_reg(s,0x040001c0,2)&0x80u) && read_reg(s,0x040001c2,2)==rx);
}
static void power_write(DevSpi* s,unsigned index,uint8_t value){
    control(s,0x8800);transfer(s,(uint8_t)index,0,64,0);control(s,0x8000);transfer(s,value,0,64,0);
}
static void adc(DevSpi* s,uint8_t command,unsigned sample){
    control(s,0x8a00);transfer(s,command,0,64,0);
    transfer(s,0,(uint8_t)(sample>>5),64,0);
    control(s,0x8200);transfer(s,0,(uint8_t)(sample<<3),64,0);
}
static void contact_samples(void){
    DevSpi s;dev_spi_reset(&s);CHECK(!dev_spi_pen_irq_low(&s));
    s.touch=(DevTouch){1,31,23}; /* firmware calibration point 1 (one-based) */
    CHECK(dev_spi_pen_irq_low(&s));
    adc(&s,0x90,512);adc(&s,0xd0,512);
    s.touch=(DevTouch){1,223,167};
    adc(&s,0x90,3584);adc(&s,0xd0,3584);
    adc(&s,0xb0,1024);adc(&s,0xc0,2048);
    s.touch=(DevTouch){1,0,0};
    adc(&s,0x90,21);adc(&s,0x98,16);adc(&s,0xd0,16);
    s.touch.y=1;adc(&s,0x90,42);
    s.touch.y=24;adc(&s,0x90,534);
    s.touch=(DevTouch){1,255,191};
    adc(&s,0x90,4094);adc(&s,0xd0,4094);
    // The command latches the sample. Releasing before its reply preserves it.
    control(&s,0x8a00);transfer(&s,0xd0,0,64,0);
    s.touch.down=0;CHECK(!dev_spi_pen_irq_low(&s));
    transfer(&s,0,127,64,0);control(&s,0x8200);transfer(&s,0,0xf0,64,0);
    adc(&s,0xd0,0);adc(&s,0x90,4095);
    adc(&s,0xb0,0);adc(&s,0xc0,4095);
    s.touch=(DevTouch){1,31,23};
    for(unsigned pd=0;pd<4;++pd){
        adc(&s,(uint8_t)(0xd0u|pd),512);
        CHECK(dev_spi_pen_irq_low(&s)==(pd!=3));
    }
    adc(&s,0xd0,512);CHECK(dev_spi_pen_irq_low(&s));
}
static void power_read(DevSpi* s,unsigned index,uint8_t expected){
    control(s,0x8800);transfer(s,(uint8_t)(index|0x80u),0,64,0);control(s,0x8000);transfer(s,0,expected,64,0);
}
static void flash_read(DevSpi* s,uint32_t address,uint8_t* bytes,unsigned count){
    control(s,0x8900);transfer(s,3,0,64,0);transfer(s,(uint8_t)(address>>16),0,64,0);
    transfer(s,(uint8_t)(address>>8),0,64,0);transfer(s,(uint8_t)address,0,64,0);
    for(unsigned i=0;i<count;++i){
        uint32_t irq=0;if(i+1==count)control(s,0x8100);
        CHECK(dev_spi_write(s,1,0x040001c2,1,0)==DEV_SPI_OK);
        CHECK(dev_spi_advance(s,s->time+64,&irq)==DEV_SPI_OK && !irq);
        bytes[i]=(uint8_t)read_reg(s,0x040001c2,1);
    }
}
int main(void){
    DevSpi s;uint32_t irq=0,value=0;dev_spi_reset(&s);
    CHECK(read_reg(&s,0x040001c0,4)==0);
    CHECK(dev_spi_read(&s,0,0x040001c0,2,&value)==DEV_SPI_ACCESS);
    CHECK(dev_spi_write(&s,1,0x040001c1,2,0)==DEV_SPI_ACCESS);
    CHECK(dev_spi_write(&s,1,0x040001c2,1,0xff)==DEV_SPI_OK && !s.busy);
    const unsigned ticks[4]={64,128,256,512};
    for(unsigned baud=0;baud<4;++baud){
        dev_spi_reset(&s);control(&s,0xc800|baud);transfer(&s,0x80,0,ticks[baud],1u<<23);
        control(&s,0xc000|baud);transfer(&s,0,0x0d,ticks[baud],1u<<23);
        CHECK(!s.phase);
    }
    dev_spi_reset(&s);power_write(&s,3,0xff);power_read(&s,3,3);
    power_write(&s,2,0xff);power_read(&s,2,1);
    power_write(&s,1,0xff);power_read(&s,1,0);
    power_write(&s,4,0xff);power_read(&s,4,0x47);
    power_write(&s,0,0xbf);power_read(&s,0,0x3d);
    /* Deselecting after the command makes the next byte a new command. */
    dev_spi_reset(&s);control(&s,0x8000);transfer(&s,0x80,0,64,0);
    control(&s,0x8800);transfer(&s,0x83,0,64,0);control(&s,0x8000);transfer(&s,0,0,64,0);
    /* Packed word access writes control first, then starts its low data byte. */
    dev_spi_reset(&s);CHECK(dev_spi_write(&s,1,0x040001c0,4,0x00808800)==DEV_SPI_OK);
    CHECK(read_reg(&s,0x040001c0,4)==0x8880);
    CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_BUSY);
    CHECK(dev_spi_write(&s,1,0x040001c0,2,0)==DEV_SPI_BUSY);
    CHECK(dev_spi_advance(&s,64,&irq)==DEV_SPI_OK && !irq);
    control(&s,0x8000);transfer(&s,0,0x0d,64,0);CHECK(read_reg(&s,0x040001c0,4)==0x000d8000);
    CHECK(dev_spi_write(&s,1,0x040001c3,1,0xff)==DEV_SPI_OK && !s.busy);
    CHECK(read_reg(&s,0x040001c3,1)==0);
    for(unsigned device=1;device<4;device+=2){
        dev_spi_reset(&s);control(&s,0x8000u|(device<<8));
        CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==(device==1?DEV_SPI_FIRMWARE:DEV_SPI_RESERVED));
        CHECK(!s.busy);
    }
    dev_spi_reset(&s);control(&s,0xffff);CHECK(read_reg(&s,0x040001c0,2)==0xcf03);
    control(&s,0x8400);CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_WIDTH);
    dev_spi_reset(&s);control(&s,0x8800);transfer(&s,0,0,64,0);control(&s,0x8000);
    CHECK(dev_spi_write(&s,1,0x040001c2,1,0x40)==DEV_SPI_OK);
    CHECK(dev_spi_advance(&s,128,&irq)==DEV_SPI_POWER_OFF && s.power[0]==0x0d);
    dev_spi_reset(&s);control(&s,0x8000);CHECK(dev_spi_write(&s,1,0x040001c2,1,0x85)==DEV_SPI_OK);
    CHECK(dev_spi_advance(&s,64,&irq)==DEV_SPI_REGISTER);
    dev_spi_reset(&s);CHECK(dev_spi_advance(&s,UINT64_MAX-63,&irq)==DEV_SPI_OK);
    control(&s,0x8000);CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_CLOCK && !s.busy);
    CHECK(dev_spi_advance(&s,UINT64_MAX-64,&irq)==DEV_SPI_CLOCK);
    dev_spi_reset(&s);control(&s,0xc900);transfer(&s,5,0,64,1u<<23);
    transfer(&s,0xff,0,64,1u<<23);CHECK(s.flash_command==5 && s.phase==1);
    control(&s,0xc100);transfer(&s,0,0,64,1u<<23);CHECK(!s.phase);
    dev_spi_reset(&s);control(&s,0x8900);
    transfer(&s,3,0,64,0);transfer(&s,0x12,0,64,0);transfer(&s,0x34,0,64,0);transfer(&s,0x56,0,64,0);
    CHECK(s.flash_address==0x123456 && s.phase==4);
    control(&s,0x8100);CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_OK);
    CHECK(dev_spi_advance(&s,320,&irq)==DEV_SPI_FIRMWARE_DATA && s.flash_address==0x123456);
    dev_spi_reset(&s);dev_spi_enable_virtual_settings(&s);uint8_t data[512];
    flash_read(&s,0x1d,data,5);CHECK(data[0]==0x20 && data[1]==0xff && data[2]==0xff && data[3]==0xc0 && data[4]==0x7f);
    flash_read(&s,0x36,data,10);CHECK(data[0]==2 && data[1]==0x49 && data[2]==0x56 && data[3]==0x41 && data[4]==0x4c && data[5]==1);
    CHECK(data[6]==0xfe && data[7]==0x3f && data[8]==0xff && data[9]==0xff);
    CHECK((data[0]&3u)==2u); /* unicast, locally administered */
    flash_read(&s,0x3fe00,data,sizeof(data));
    CHECK(data[0]==5 && data[3]==1 && data[4]==1 && data[6]=='I' && data[0x1a]==7);
    CHECK(data[0x58]==0 && data[0x59]==2 && data[0x5c]==32 && data[0x5d]==24);
    CHECK(data[0x5e]==0 && data[0x5f]==14 && data[0x62]==224 && data[0x63]==168);
    CHECK(data[0x64]==0x71 && data[0x65]==0xec && data[0x70]==0 && data[0x170]==1);
    CHECK(data[0x72]==0x05 && data[0x73]==0x78 && data[0x172]==0x05 && data[0x173]==0x78);
    for(unsigned i=0;i<0x70;++i)CHECK(data[i]==data[i+256]);
    CHECK(data[0x74]==0xff && data[0x1ff]==0xff && !s.phase);
    control(&s,0x8900);transfer(&s,3,0,64,0);transfer(&s,0,0,64,0);transfer(&s,2,0,64,0);transfer(&s,0,0,64,0);
    CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_OK);
    CHECK(dev_spi_advance(&s,s.time+64,&irq)==DEV_SPI_FIRMWARE_DATA && s.flash_address==0x200);
    dev_spi_reset(&s);dev_spi_enable_virtual_settings(&s);control(&s,0x8900);
    transfer(&s,3,0,64,0);transfer(&s,0,0,64,0);transfer(&s,0,0,64,0);transfer(&s,0x40,0,64,0);
    CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_OK);
    CHECK(dev_spi_advance(&s,s.time+64,&irq)==DEV_SPI_FIRMWARE_DATA && s.flash_address==0x40);
    dev_spi_reset(&s);control(&s,0x8900);
    transfer(&s,3,0,64,0);transfer(&s,0,0,64,0);transfer(&s,0,0,64,0);transfer(&s,0x36,0,64,0);
    CHECK(dev_spi_write(&s,1,0x040001c2,1,0)==DEV_SPI_OK);
    CHECK(dev_spi_advance(&s,s.time+64,&irq)==DEV_SPI_FIRMWARE_DATA && s.flash_address==0x36);
    const unsigned samples[]={2000,4095,0,0,4095,0,0,2142};
    for(unsigned mode=0;mode<2;++mode)for(unsigned channel=0;channel<8;++channel){
        dev_spi_reset(&s);control(&s,0xca01);
        unsigned sample=mode?samples[channel]&0xff0:samples[channel];
        transfer(&s,(uint8_t)(0x84|(channel<<4)|(mode<<3)),0,128,1u<<23);
        transfer(&s,0,(uint8_t)(sample>>5),128,1u<<23);
        transfer(&s,0,(uint8_t)(sample<<3),128,1u<<23);transfer(&s,0,0,128,1u<<23);
    }
    dev_spi_reset(&s);control(&s,0x8a01);transfer(&s,0x94,0,128,0);transfer(&s,0,0x7f,128,0);
    transfer(&s,0xd4,0xf8,128,0); /* next command overlaps the old low reply byte */
    transfer(&s,0,0,128,0);control(&s,0x8201);transfer(&s,0,0,128,0);CHECK(!s.phase);
    control(&s,0x8a01);transfer(&s,0xe0,0,128,0);transfer(&s,0,0x7f,128,0);transfer(&s,0,0xf8,128,0);
    control(&s,0x8000);transfer(&s,0x82,0,64,0); /* selecting another device drops prior touch reply */
    control(&s,0x8a01);transfer(&s,0xe4,0,128,0);transfer(&s,0,0,128,0);transfer(&s,0,0,128,0);
    power_write(&s,2,1);control(&s,0x8a01);transfer(&s,0xe4,0,128,0);transfer(&s,0,0x40,128,0);transfer(&s,0,0,128,0);
    contact_samples();
    puts("DEV_SPI_PASS");printf("checks=%u\n",checks);return 0;
}
