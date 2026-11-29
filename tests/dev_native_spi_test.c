/* Native-mode backup-chip SPI ("byte at once") against the reference card
 * model. Authored data only. A fake chip records every byte, CS-hold flag and
 * release it receives; the reference card is polled until AUXSPICNT bit 7
 * clears, the native card must never show it set. Both chips must receive the
 * identical sequence and the guest must read identical bytes back. */
#include "dev_card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native SPI check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
typedef struct Chip {uint64_t time;uint32_t state;unsigned events;uint32_t log[4096];} Chip;
static DevCardResult chip_advance(void* c,uint64_t t){Chip* chip=(Chip*)c;if(t<chip->time)return DEV_CARD_CLOCK;chip->time=t;return DEV_CARD_OK;}
static void note(Chip* chip,uint32_t event){if(chip->events<4096)chip->log[chip->events]=event;++chip->events;}
static DevCardResult chip_transfer(void* c,uint8_t tx,int last,uint8_t* rx){
    Chip* chip=(Chip*)c;*rx=(uint8_t)((chip->state>>24)^tx);
    chip->state=chip->state*1103515245u+tx+(last?7u:0u);note(chip,0x100u|tx|(last?0x200u:0u));return DEV_CARD_OK;
}
static DevCardResult chip_release(void* c){Chip* chip=(Chip*)c;chip->state^=0x5a5a5a5au;note(chip,0x400u);return DEV_CARD_OK;}
static Chip chips[2];static DevCard cards[2];static uint64_t now[2];
static uint32_t reg(unsigned k,uint32_t a,unsigned n){uint32_t v=0;CHECK(dev_card_read(&cards[k],1,a,n,&v)==DEV_CARD_OK);return v;}
static void both_write(uint32_t a,unsigned n,uint32_t v){
    for(unsigned k=0;k<2;++k)CHECK(dev_card_write(&cards[k],1,a,n,v)==DEV_CARD_OK);
    /* Reference: poll as the guest does, one tick at a time. Native: never busy. */
    while(reg(0,0x040001a0,2)&0x80u){++now[0];CHECK(dev_card_advance(&cards[0],now[0])==DEV_CARD_OK);}
    CHECK(!(reg(1,0x040001a0,2)&0x80u));
    now[1]+=3;CHECK(dev_card_advance(&cards[1],now[1])==DEV_CARD_OK);
    CHECK(reg(0,0x040001a0,4)==reg(1,0x040001a0,4)); /* control and received byte */
    CHECK(reg(0,0x040001a2,1)==reg(1,0x040001a2,1));
}
static uint64_t state=0x0123456789abcdefull;
static uint32_t next(void){state=state*6364136223846793005ull+1442695040888963407ull;return (uint32_t)(state>>33);}
int main(void){
    for(unsigned k=0;k<2;++k){
        dev_card_reset(&cards[k]);chips[k].state=0x13579bdfu;
        DevCardSerial serial;serial.context=&chips[k];serial.advance=chip_advance;serial.transfer=chip_transfer;serial.release=chip_release;
        CHECK(dev_card_bind_serial(&cards[k],serial)==DEV_CARD_OK);
        CHECK(dev_card_owner(&cards[k],1)==DEV_CARD_OK);
    }
    cards[1].serial_immediate=1;
    unsigned long long bytes=0;
    for(unsigned session=0;session<20000;++session){
        const uint32_t clock=next()&3u;
        both_write(0x040001a0,2,0xa040u|clock);                 /* SPI mode, chip select held */
        const unsigned count=1+next()%24;
        for(unsigned i=0;i<count;++i){
            const unsigned last=i+1==count;
            if(last)both_write(0x040001a0,2,0xa000u|clock);     /* release CS after this byte */
            const uint32_t tx=next()&0xffu;
            switch(next()%3){
            case 0:both_write(0x040001a2,1,tx);break;
            case 1:both_write(0x040001a2,2,tx);break;
            default:both_write(0x040001a0,4,(tx<<16)|(last?0xa000u:0xa040u)|clock);break;
            }
            ++bytes;
        }
        if(next()&1)both_write(0x040001a0,2,0x8000u);           /* leave SPI mode */
        if(!(session%7)){now[0]+=1000;now[1]+=1000;CHECK(dev_card_advance(&cards[0],now[0])==DEV_CARD_OK && dev_card_advance(&cards[1],now[1])==DEV_CARD_OK);}
    }
    CHECK(chips[0].events==chips[1].events && chips[0].events<=4096u*1000u);
    CHECK(!memcmp(chips[0].log,chips[1].log,sizeof(chips[0].log)) && chips[0].state==chips[1].state);
    CHECK(cards[0].serial_bytes==bytes && cards[1].serial_bytes==bytes);
    CHECK(chips[1].time<=chips[0].time);                         /* native chip time never runs ahead */
    /* The declared difference: right after the data write, the reference still
     * reports busy and the old byte; the native card has the new byte already. */
    for(unsigned k=0;k<2;++k)CHECK(dev_card_write(&cards[k],1,0x040001a0,2,0xa040)==DEV_CARD_OK);
    for(unsigned k=0;k<2;++k)CHECK(dev_card_write(&cards[k],1,0x040001a2,1,0x3c)==DEV_CARD_OK);
    CHECK((reg(0,0x040001a0,2)&0x80u) && !(reg(1,0x040001a0,2)&0x80u));
    printf("dev_native_spi checks=%llu bytes=%llu chip_events=%u\n",checks,bytes,chips[0].events);
    return 0;
}
