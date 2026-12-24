/* Programmed DMA registers and internal cursors are distinct. Timed channels
 * wait for the corresponding device request before the scheduler moves data. */
#include "dev_dma.h"
#include <string.h>
void dev_dma_reset(DevDma* s){memset(s,0,sizeof(*s));}
static void set_running(DevDma* s,unsigned cpu,unsigned channel,unsigned running){
    unsigned bit=1u<<(4u*cpu+channel);
    s->channel[cpu][channel].running=running;
    if(running)s->running_channels|=bit;
    else s->running_channels&=~bit;
}
void dev_dma_card_request(DevDma* s,unsigned cpu,int ready){if(cpu<2)s->card_ready[cpu]=ready!=0;}
void dev_dma_geometry_request(DevDma* s,int ready){
    if(!ready)return;
    for(unsigned ch=0;ch<4;++ch){DevDmaChannel* d=&s->channel[0][ch];
        if(d->running && d->geometry && !d->burst)d->burst=d->remaining<112?d->remaining:112;
    }
}
int dev_dma_address(uint32_t a){return a>=0x040000b0 && a<0x040000f0;}
static uint32_t address_mask(unsigned cpu,unsigned channel,int destination){
    if(!cpu || (destination?channel==3:channel!=0))return 0x0ffffffe;
    return 0x07fffffe;
}
static uint32_t count_mask(unsigned cpu,unsigned channel){return !cpu?0x1fffff:channel==3?0xffff:0x3fff;}
static uint32_t transfer_count(unsigned cpu,unsigned ch,uint32_t control){
    uint32_t mask=count_mask(cpu,ch),count=control&mask;
    return count?count:mask+1;
}
static void request_blank(DevDma* s,unsigned cpu,DevDmaBlank edge){
    if(!(s->running_channels & (15u << (4u*cpu))))return;
    for(unsigned ch=0;ch<4;++ch){
        DevDmaChannel* d=&s->channel[cpu][ch];
        if(!d->running || d->blank!=edge || d->burst)continue;
        d->remaining=transfer_count(cpu,ch,d->control);
        if(d->destination_mode==3)d->current_destination=d->destination&~(d->width-1);
        d->burst=d->remaining;
    }
}
void dev_dma_vblank(DevDma* s){
    request_blank(s,0,DEV_DMA_VBLANK);
    request_blank(s,1,DEV_DMA_VBLANK);
}
void dev_dma_hblank(DevDma* s){
    request_blank(s,0,DEV_DMA_HBLANK);
}
static int access(unsigned cpu,uint32_t a,unsigned n){
    return cpu<2 && (n==1 || n==2 || n==4) && !(a&(n-1)) && dev_dma_address(a) &&
           (a&3u)+n<=4 && (a<0x040000e0 || !cpu);
}
static uint32_t byte_mask(unsigned n){return n==4?0xffffffffu:(1u<<(n*8))-1u;}
DevDmaResult dev_dma_read(const DevDma* s,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return DEV_DMA_ACCESS;
    uint32_t reg;
    if(a>=0x040000e0)reg=s->fill[(a-0x040000e0)/4];
    else{
        uint32_t offset=a-0x040000b0;const DevDmaChannel* d=&s->channel[cpu][offset/12];
        unsigned which=(offset%12)/4;reg=which==0?d->source:which==1?d->destination:d->control;
    }
    *value=(reg>>((a&3u)*8))&byte_mask(n);return DEV_DMA_OK;
}
DevDmaResult dev_dma_write(DevDma* s,unsigned cpu,uint32_t a,unsigned n,uint32_t value){
    if(!access(cpu,a,n))return DEV_DMA_ACCESS;
    uint32_t mask=byte_mask(n)<<((a&3u)*8),bits=value<<((a&3u)*8);
    if(a>=0x040000e0){uint32_t* reg=&s->fill[(a-0x040000e0)/4];*reg=(*reg&~mask)|(bits&mask);return DEV_DMA_OK;}
    uint32_t offset=a-0x040000b0;unsigned channel=offset/12,which=(offset%12)/4;
    DevDmaChannel* d=&s->channel[cpu][channel];
    uint32_t* reg=which==0?&d->source:which==1?&d->destination:&d->control;
    uint32_t next=(*reg&~mask)|(bits&mask);
    if(which<2){*reg=next&address_mask(cpu,channel,which==1);return DEV_DMA_OK;}
    if(cpu)next&=0xf7e00000u|count_mask(cpu,channel);
    if(!(d->control&0x80000000u) && (next&0x80000000u)){
        unsigned timing=cpu?(next>>28)&3u:(next>>27)&7u;
        DevDmaBlank blank=timing==1?DEV_DMA_VBLANK:(!cpu && timing==2?DEV_DMA_HBLANK:DEV_DMA_NO_BLANK);
        if(timing && !blank && timing!=(cpu?2u:5u) && (cpu || timing!=7))return DEV_DMA_TRIGGER;
        if(((next>>23)&3u)==3)return DEV_DMA_SOURCE_MODE;
        d->width=next&0x04000000u?4u:2u;d->source_mode=(next>>23)&3u;d->destination_mode=(next>>21)&3u;
        d->current_source=d->source&~(d->width-1);d->current_destination=d->destination&~(d->width-1);
        d->remaining=blank?0:transfer_count(cpu,channel,next);
        d->blank=blank;d->card=timing==(cpu?2u:5u);d->geometry=!cpu && timing==7;d->burst=0;d->reload_count=d->remaining;
        set_running(s,cpu,channel,1);
    }
    if(!(next&0x80000000u)){set_running(s,cpu,channel,0);d->remaining=0;}
    d->control=next;return DEV_DMA_OK;
}
int dev_dma_unit_inert(unsigned cpu,const DevDmaUnit* unit){
    if(!cpu)return unit->source<0x02000000u && unit->destination<0x02000000u;
    /* ARM7: the 16 KiB boot ROM. Reads from outside it return FFh bytes and the ROM
     * takes no writes (GBATEK, "DS Memory Control - BIOS"). A unit with only one end
     * there is not covered: the runtime would have to supply or store a value. */
    return (uint64_t)unit->source+unit->width<=0x4000u && (uint64_t)unit->destination+unit->width<=0x4000u;
}
int dev_dma_next(const DevDma* s,unsigned cpu,DevDmaUnit* unit){
    if(cpu>1 || !unit)return 0;
    for(unsigned ch=0;ch<4;++ch){const DevDmaChannel* d=&s->channel[cpu][ch];
        if(d->running && (!d->card || s->card_ready[cpu]) && (!(d->geometry || d->blank) || d->burst)){unit->source=d->current_source;unit->destination=d->current_destination;unit->width=d->width;unit->channel=ch;return 1;}
    }
    return 0;
}
uint32_t dev_dma_complete(DevDma* s,unsigned cpu,unsigned channel){
    if(cpu>1 || channel>3)return 0;
    DevDmaChannel* d=&s->channel[cpu][channel];if(!d->running || !d->remaining)return 0;
    uint32_t source_step=d->source_mode==2?0:d->source_mode==1?0u-d->width:d->width;
    uint32_t destination_step=d->destination_mode==2?0:d->destination_mode==1?0u-d->width:d->width;
    d->current_source=(d->current_source+source_step)&address_mask(cpu,channel,0);
    d->current_destination=(d->current_destination+destination_step)&address_mask(cpu,channel,1);
    if(d->card)s->card_ready[cpu]=0;
    if(d->burst)--d->burst;
    ++s->units[cpu];if(--d->remaining)return 0;
    if(!(d->control&0x02000000u) || !(d->card || d->geometry || d->blank)){
        set_running(s,cpu,channel,0);d->control&=~0x80000000u;
    }else if(!d->blank){
        d->remaining=d->reload_count;
        if(d->destination_mode==3)d->current_destination=d->destination&~(d->width-1);
    } /* A repeating HBlank or VBlank channel samples the registers on its next edge. */
    return d->control&0x40000000u?1u<<(8+channel):0;
}
