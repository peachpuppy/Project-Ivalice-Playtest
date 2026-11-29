/* Original DS SPI/power-device model from public GBATEK register descriptions.
 * Virtual DS Lite defaults and instruction-boundary serial timing are chosen
 * compatibility state; no firmware image or third-party implementation. */
#include "dev_spi.h"
#include <string.h>
void dev_spi_reset(DevSpi* s){
    memset(s,0,sizeof(*s));s->power[0]=0x0d;s->power[4]=0x43;
}
static void put16(uint8_t* bytes,unsigned offset,uint16_t value){bytes[offset]=(uint8_t)value;bytes[offset+1]=(uint8_t)(value>>8);}
void dev_spi_enable_virtual_settings(DevSpi* s){
    memset(s->user,0,sizeof(s->user));memset(s->user+0x74,0xff,sizeof(s->user)-0x74);
    s->user[0]=5;s->user[3]=s->user[4]=1;
    const char name[]="Ivalice";for(unsigned i=0;i<sizeof(name)-1;++i)s->user[6+2*i]=(uint8_t)name[i];
    s->user[0x1a]=(uint8_t)(sizeof(name)-1);
    put16(s->user,0x58,512);put16(s->user,0x5a,512);s->user[0x5c]=32;s->user[0x5d]=24;
    put16(s->user,0x5e,3584);put16(s->user,0x60,3584);s->user[0x62]=224;s->user[0x63]=168;
    put16(s->user,0x64,0xec71);memset(s->user+0x6c,0xff,4);
    uint32_t crc=0xffff;
    for(unsigned i=0;i<0x70;++i){crc^=s->user[i];for(unsigned b=0;b<8;++b)crc=(crc>>1)^((crc&1u)?0xa001u:0u);}
    put16(s->user,0x72,(uint16_t)crc);s->virtual_settings=1;
}
int dev_spi_set_radio_data(DevSpi* s,const uint8_t* data,unsigned size){
    if(!data || size!=sizeof(s->radio))return 0;
    memcpy(s->radio,data,size);s->radio_valid=1;return 1;
}
int dev_spi_address(uint32_t a){return a>=0x040001c0 && a<0x040001c4;}
static int access(unsigned cpu,uint32_t a,unsigned n){
    return cpu==1 && dev_spi_address(a) && (n==1 || n==2 || n==4) && !(a&(n-1)) && (a&3u)+n<=4;
}
DevSpiResult dev_spi_read(const DevSpi* s,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return DEV_SPI_ACCESS;
    uint32_t v=s->control|(s->busy?0x80u:0u)|((uint32_t)s->data<<16);
    *value=(v>>((a&3u)*8))&(n==4?0xffffffffu:(1u<<(8*n))-1u);return DEV_SPI_OK;
}
static DevSpiResult start(DevSpi* s,uint8_t value){
    if(!(s->control&0x8000u))return DEV_SPI_OK;
    if(s->busy)return DEV_SPI_BUSY;
    if(s->control&0x400u)return DEV_SPI_WIDTH;
    unsigned device=(s->control>>8)&3u;
    if(device==1){if(!s->phase && value!=3 && value!=5)return DEV_SPI_FIRMWARE;}
    else if(device==3)return DEV_SPI_RESERVED;
    uint64_t duration=64ull<<(s->control&3u);
    if(duration>UINT64_MAX-s->time)return DEV_SPI_CLOCK;
    s->tx=value;s->hold=(s->control>>11)&1u;s->irq=(s->control>>14)&1u;
    s->deadline=s->time+duration;s->busy=1;return DEV_SPI_OK;
}
DevSpiResult dev_spi_write(DevSpi* s,unsigned cpu,uint32_t a,unsigned n,uint32_t value){
    if(!access(cpu,a,n))return DEV_SPI_ACCESS;
    if(a<0x040001c2){
        unsigned shift=(a&1u)*8;uint32_t mask=(n==1?0xffu:0xffffu)<<shift;
        unsigned next=((s->control&~mask)|((value<<shift)&mask))&0xcf03u;
        if(s->busy && ((next^s->control)&0x8300u))return DEV_SPI_BUSY;
        if((next^s->control)&0x8300u)s->phase=0;
        s->control=(uint16_t)next;
        if(n==4)return start(s,(uint8_t)(value>>16));
        return DEV_SPI_OK;
    }
    return a==0x040001c2?start(s,(uint8_t)value):DEV_SPI_OK;
}
static DevSpiResult power_byte(DevSpi* s){
    if(!s->phase){
        unsigned index=s->tx&0x7fu;if(index>=5)return DEV_SPI_REGISTER;
        s->index=(uint8_t)index;s->reading=(uint8_t)(s->tx>>7);s->phase=1;s->data=0;return DEV_SPI_OK;
    }
    if(s->reading){s->data=s->power[s->index];return DEV_SPI_OK;}
    uint8_t value=s->tx;
    if(s->index==0){if(value&0x40u)return DEV_SPI_POWER_OFF;s->power[0]=(uint8_t)(value&0x3du);}
    else if(s->index==2)s->power[2]=(uint8_t)(value&1u);
    else if(s->index==3)s->power[3]=(uint8_t)(value&3u);
    else if(s->index==4)s->power[4]=(uint8_t)(0x40u|(value&7u));
    /* Battery status is read-only; writes are ignored. */
    s->data=0;return DEV_SPI_OK;
}
static DevSpiResult flash_byte(DevSpi* s){
    /* Only explicitly supplied configuration ranges are readable. No code. */
    if(!s->phase){s->flash_command=s->tx;s->flash_address=0;s->phase=1;s->data=0;return DEV_SPI_OK;}
    /* No program/erase operation or write-enable command is implemented. */
    if(s->flash_command==5){s->data=0;return DEV_SPI_OK;}
    if(s->phase<4){s->flash_address=(s->flash_address<<8)|s->tx;++s->phase;s->data=0;return DEV_SPI_OK;}
    if(!s->virtual_settings)return DEV_SPI_FIRMWARE_DATA;
    if(s->radio_valid && s->flash_address>=0x2a && s->flash_address<0x200){s->data=s->radio[s->flash_address-0x2a];}
    else if(s->flash_address>=0x1d && s->flash_address<=0x21){
        static const uint8_t header[]={0x20,0xff,0xff,0xc0,0x7f};s->data=header[s->flash_address-0x1d];
    }else if(s->flash_address>=0x36 && s->flash_address<0x40){
        /* Project-authored locally administered unicast identity; no network. */
        static const uint8_t identity[]={0x02,0x49,0x56,0x41,0x4c,0x01,0xfe,0x3f,0xff,0xff};
        s->data=identity[s->flash_address-0x36];
    }else if(s->flash_address>=0x3fe00 && s->flash_address<0x40000){
        unsigned offset=s->flash_address&0xffu;
        s->data=offset==0x70?(uint8_t)(s->flash_address>=0x3ff00):s->user[offset];
    }else return DEV_SPI_FIRMWARE_DATA;
    s->flash_address=(s->flash_address+1u)&0xffffffu;return DEV_SPI_OK;
}
int dev_spi_pen_irq_low(const DevSpi* s){
    /* AK4181A idle pin: both power bits set disable pen detection. */
    return s->touch.down && (s->touch_command&3u)!=3u;
}
static uint16_t position_sample(unsigned pixel,unsigned extent){
    /* Invert the one-based virtual firmware calibration above. Both axes
     * have raw 512 and 3584 at 1/8 and 7/8 of their display extent. Round
     * away from the first anchor so integer guest division lands on the pixel. */
    unsigned one_based=pixel+1u;
    unsigned raw=(one_based*4096u+(one_based>extent/8u?extent-1u:0u))/extent;
    return (uint16_t)(raw<4095u?raw:4094u); /* keep the released Y sentinel distinct */
}
static DevSpiResult touch_byte(DevSpi* s){
    /* DS Lite ADC model, GBATEK TSC control/reply descriptions.
     * Temperature2000/2142 gives approximately24C from the documented delta
     * formula. These are declared synthetic readings, not host sensor data.
     * A host mouse supplies position and synthetic Z1/Z2 readings. */
    s->data=s->phase?(uint8_t)(s->touch_shift>>8):0;
    s->touch_shift=(uint16_t)(s->touch_shift<<8);
    if(s->tx&0x80){
        if(s->phase==1)return DEV_SPI_TOUCH; /* first reply byte must precede next command */
        unsigned channel=(s->tx>>4)&7u,single=(s->tx>>2)&1u;
        if(!single && channel!=1 && channel!=3 && channel!=4 && channel!=5 && channel!=6)return DEV_SPI_TOUCH;
        static const uint16_t idle[]={2000,4095,0,0,4095,0,2048,2142};
        uint16_t sample=idle[channel];
        if(s->touch.down){
            if(channel==1)sample=position_sample(s->touch.y,192);
            if(channel==5)sample=position_sample(s->touch.x,256);
            if(channel==3)sample=1024;
            if(channel==4)sample=2048;
        }
        if(channel==6)sample=single?((s->power[2]&1)?2048:0):4095;
        if(s->tx&8)sample&=0xff0; /* 8bit conversion drops lowest four ADC bits */
        s->touch_command=s->tx;s->touch_shift=(uint16_t)(sample<<3);s->phase=1;
    }else if(s->phase)s->phase=2;
    return DEV_SPI_OK;
}
DevSpiResult dev_spi_advance(DevSpi* s,uint64_t now,uint32_t* irq){
    if(!irq || now<s->time)return DEV_SPI_CLOCK;
    *irq=0;s->time=now;
    if(!s->busy || now<s->deadline)return DEV_SPI_OK;
    DevSpi next=*s;unsigned device=(s->control>>8)&3u;
    DevSpiResult result=device==1?flash_byte(&next):device==2?touch_byte(&next):power_byte(&next);
    if(result!=DEV_SPI_OK)return result;
    next.busy=0;if(!next.hold)next.phase=0;
    if(next.irq)*irq=1u<<23;
    *s=next;return DEV_SPI_OK;
}
