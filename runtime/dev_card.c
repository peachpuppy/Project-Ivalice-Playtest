/* Original normal-mode, read-only DS cartridge transport. Hardware facts:
 * https://mgba-emu.github.io/gbatek/#dscartridgeprotocol
 * Declared post-loader protocol: no KEY1 handshake, BIOS or firmware code.
 * Coarse parallel-bus deadlines; no prefetch past one bounded response. */
#include "dev_card.h"
#include <string.h>
void dev_card_reset(DevCard* s){memset(s,0,sizeof(*s));s->auxiliary=0x8000;}
DevCardResult dev_card_bind(DevCard* s,DevCardSource source){
    if(!source.read || !source.size || source.capacity<source.size || source.capacity<0x20000 ||
       source.capacity>0x100000000ull || (source.capacity&(source.capacity-1)))return DEV_CARD_SOURCE;
    s->source=source;
    uint64_t mb=source.capacity>>20;if(!mb)mb=1;
    s->chip_id=0xc2u|((uint32_t)(mb-1)<<8);return DEV_CARD_OK;
}
DevCardResult dev_card_bind_serial(DevCard* s,DevCardSerial serial){
    if(!serial.context || !serial.advance || !serial.transfer || !serial.release)return DEV_CARD_SOURCE;
    s->serial=serial;return DEV_CARD_OK;
}
int dev_card_address(uint32_t a){return (a>=0x040001a0 && a<0x040001bc)||(a>=0x04100010 && a<0x04100014);}
DevCardResult dev_card_owner(DevCard* s,unsigned owner){
    if(owner>1)return DEV_CARD_ACCESS;
    if((s->busy || s->serial_busy) && owner!=s->owner)return DEV_CARD_BUSY;
    s->owner=owner;return DEV_CARD_OK;
}
static void finish(DevCard* s){
    s->busy=0;s->ready=0;
    if(s->auxiliary&0x4000)s->irq[s->transfer_cpu]|=1u<<19;
}
DevCardResult dev_card_advance(DevCard* s,uint64_t ticks){
    if(ticks<s->time)return DEV_CARD_CLOCK;
    s->time=ticks;
    if(s->serial.context){
        if(s->serial_busy && ticks>=s->serial_deadline){
            DevCardResult result=s->serial.advance(s->serial.context,s->serial_deadline);if(result!=DEV_CARD_OK)return result;
            result=s->serial.transfer(s->serial.context,s->serial_tx,(int)s->serial_last,&s->serial_rx);if(result!=DEV_CARD_OK)return result;
            s->serial_busy=0;++s->serial_bytes;
        }
        DevCardResult result=s->serial.advance(s->serial.context,ticks);if(result!=DEV_CARD_OK)return result;
    }
    if(s->busy && !s->ready && ticks>=s->deadline){if(s->length)s->ready=1;else finish(s);}
    return DEV_CARD_OK;
}
uint32_t dev_card_irq(DevCard* s,unsigned cpu){if(cpu>1)return 0;uint32_t irq=s->irq[cpu];s->irq[cpu]=0;return irq;}
int dev_card_ready(const DevCard* s,unsigned cpu){return cpu==s->owner && s->ready;}
static uint32_t mask(unsigned n){return n==4?0xffffffffu:(1u<<(n*8))-1;}
static int access(unsigned cpu,uint32_t a,unsigned n){return cpu<2 && (n==1 || n==2 || n==4) && !(a&(n-1)) && dev_card_address(a) && (a&3u)+n<=4;}
static uint32_t status(const DevCard* s){return (s->control&0x7f7fffffu)|(s->busy?0x80000000u:0)|(s->ready?0x00800000u:0);}
DevCardResult dev_card_read(DevCard* s,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return DEV_CARD_ACCESS;
    if(cpu!=s->owner){*value=0;return DEV_CARD_OK;}
    if(a>=0x04100010){
        if(n!=4)return DEV_CARD_ACCESS;
        if(s->ready){
            unsigned p=s->position;s->latch=0;
            for(unsigned i=0;i<4;++i)s->latch|=(uint32_t)s->response[p+i]<<(8*i);
            s->position+=4;s->ready=0;
            ++s->words;if(s->command[0]==0xb7)++s->rom_words;
            if(s->position==s->length)finish(s);
            else s->deadline=s->time+(uint64_t)((s->control&0x08000000u)?8:5)*(4+((s->position&511)?0:(s->control>>16)&63));
        }
        *value=s->latch;return DEV_CARD_OK;
    }
    uint32_t reg=0;
    if(a<0x040001a4)reg=s->auxiliary|(s->serial_busy?0x80u:0u)|((uint32_t)s->serial_rx<<16);
    else if(a<0x040001a8)reg=status(s);
    else {const uint8_t* bytes=a<0x040001b0?s->command:s->seeds;unsigned base=a<0x040001b0?0x040001a8:0x040001b0;
        for(unsigned i=0;i<n;++i)reg|=(uint32_t)bytes[a-base+i]<<(i*8);
        *value=reg;return DEV_CARD_OK;}
    *value=(reg>>((a&3u)*8))&mask(n);return DEV_CARD_OK;
}
static DevCardResult prepare(DevCard* s){
    if(!s->source.read)return DEV_CARD_SOURCE;
    if(s->command[0]==0xb8){for(unsigned i=0;i<s->length;++i)s->response[i]=(uint8_t)(s->chip_id>>((i&3)*8));return DEV_CARD_OK;}
    if(s->command[0]!=0xb7)return DEV_CARD_COMMAND;
    uint32_t address=0;for(unsigned i=1;i<5;++i)address=(address<<8)|s->command[i];
    address&=(uint32_t)(s->source.capacity-1);
    if(address<0x8000)address=0x8000+(address&511);
    /* Retail ROM addresses wrap inside the selected4KiB page. Capacity
     * mirroring and FF-filled trimmed tails are distinct from file bounds. */
    unsigned pos=0;
    while(pos<s->length){
        uint64_t offset=((uint64_t)(address&~4095u)|((address+pos)&4095u))&(s->source.capacity-1);
        size_t count=4096-((address+pos)&4095u);if(count>s->length-pos)count=s->length-pos;
        if(offset+count>s->source.capacity)count=(size_t)(s->source.capacity-offset);
        size_t available=offset<s->source.size?(size_t)((s->source.size-offset)<count?s->source.size-offset:count):0;
        if(available && !s->source.read(s->source.context,offset,s->response+pos,available))return DEV_CARD_SOURCE;
        memset(s->response+pos+available,0xff,count-available);pos+=(unsigned)count;
    }
    return DEV_CARD_OK;
}
DevCardResult dev_card_write(DevCard* s,unsigned cpu,uint32_t a,unsigned n,uint32_t value){
    if(!access(cpu,a,n) || a>=0x04100010)return DEV_CARD_ACCESS;
    if(cpu!=s->owner)return DEV_CARD_OK;
    if(a<0x040001a4){
        unsigned shift=(a&3)*8;uint32_t next=(s->auxiliary&~(mask(n)<<shift))|(value<<shift);
        int data=a<=0x040001a2 && a+n>0x040001a2;
        if((s->busy || s->serial_busy) && ((next^s->auxiliary)&0xa000))return DEV_CARD_BUSY;
        if(data && (next&0xa000)==0xa000){
            if(!s->serial.context)return DEV_CARD_MODE;
            if(s->serial_busy)return DEV_CARD_BUSY;
            uint64_t delay=64ull<<(next&3);if(s->time>UINT64_MAX-delay)return DEV_CARD_CLOCK;
            s->serial_tx=(uint8_t)(value>>((0x040001a2-a)*8));s->serial_last=!(next&0x40);
            s->serial_busy=1;s->serial_deadline=s->time+delay;
            if(s->serial_immediate){
                DevCardResult result=s->serial.advance(s->serial.context,s->time);if(result!=DEV_CARD_OK)return result;
                result=s->serial.transfer(s->serial.context,s->serial_tx,(int)s->serial_last,&s->serial_rx);if(result!=DEV_CARD_OK)return result;
                s->serial_busy=0;s->serial_deadline=s->time;++s->serial_bytes;
            }
        }
        if((s->auxiliary&0xa000)==0xa000 && (next&0xa000)!=0xa000 && s->serial.context){
            DevCardResult result=s->serial.release(s->serial.context);if(result!=DEV_CARD_OK)return result;
        }
        s->auxiliary=(uint16_t)(next&0xe043);return DEV_CARD_OK;
    }
    if(a>=0x040001a8){
        if(s->busy)return DEV_CARD_BUSY;
        uint8_t* bytes=a<0x040001b0?s->command:s->seeds;unsigned base=a<0x040001b0?0x040001a8:0x040001b0;
        for(unsigned i=0;i<n;++i)bytes[a-base+i]=(uint8_t)(value>>(8*i));
        s->seeds[8]&=0x7f;s->seeds[10]&=0x7f;return DEV_CARD_OK;
    }
    unsigned shift=(a&3)*8;uint32_t next=(status(s)&~(mask(n)<<shift))|(value<<shift);
    if(s->busy)return DEV_CARD_BUSY;
    s->control=(next&0x7f7f7fffu)|(s->control&0x20000000u);
    if(!(next&0x80000000u))return DEV_CARD_OK;
    if(s->serial_busy)return DEV_CARD_BUSY;
    if((s->auxiliary&0xa000)!=0x8000 || (next&0x40000000u))return DEV_CARD_MODE;
    unsigned length=(next>>24)&7;s->length=length==7?4:length?256u<<length:0;
    DevCardResult result=prepare(s);if(result!=DEV_CARD_OK)return result;
    s->transfer_cpu=cpu;s->position=0;s->busy=1;s->ready=0;
    ++s->transfers;
    s->deadline=s->time+(uint64_t)((next&0x08000000u)?8:5)*(8+(next&8191)+(s->length?4+((next>>16)&63):0));
    return DEV_CARD_OK;
}
