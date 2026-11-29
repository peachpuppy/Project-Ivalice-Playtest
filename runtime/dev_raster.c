/* Original coarse raster/status model; no pixel renderer or guest CPU code.
 * 2130 system ticks per line,263 lines; status/IRQs retire at host boundaries.
 * Mid-line comparator writes update status but do not synthesize an IRQ. */
#include "dev_raster.h"
#include <string.h>
#define LINE 2130u
#define FRAME (2130u*263u)
#define ARM7_HBLANK_TICK 1613u
void dev_raster_reset(DevRaster* r){memset(r,0,sizeof(*r));}
int dev_raster_address(uint32_t a){return a>=0x04000004 && a<0x04000008;}
static int access(unsigned cpu,uint32_t a,unsigned n){return cpu<2 && dev_raster_address(a) && (n==1 || n==2 || n==4) && !(a&(n-1));}
static unsigned compare(uint16_t control){return (control>>8)|((control&0x80u)<<1);}
static uint16_t status(const DevRaster* r,unsigned cpu){
    unsigned line=(unsigned)((r->time/LINE)%263u),phase=(unsigned)(r->time%LINE);
    return (uint16_t)(r->control[cpu]|(line>=192 && line<262?1u:0u)|
        (phase>=(cpu?ARM7_HBLANK_TICK:DEV_ARM9_HBLANK_TICK)?2u:0u)|(line==compare(r->control[cpu])?4u:0u));
}
int dev_raster_read(const DevRaster* r,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return 0;
    uint32_t v=status(r,cpu)|((uint32_t)((r->time/LINE)%263u)<<16);
    unsigned shift=(a&3u)*8;uint32_t bits=n==4?UINT32_MAX:(1u<<(8*n))-1u;
    *value=(v>>shift)&bits;return 1;
}
int dev_raster_write(DevRaster* r,unsigned cpu,uint32_t a,unsigned n,uint32_t value){
    if(!access(cpu,a,n) || a>=0x04000006 || n==4)return 0;
    unsigned shift=(a&1u)*8;uint32_t bits=(n==1?0xffu:0xffffu)<<shift;
    r->control[cpu]=(uint16_t)(((r->control[cpu]&~bits)|((value<<shift)&bits))&0xffb8u);return 1;
}
/* Was a periodic edge crossed in (old,time]? Arithmetic handles long jumps. */
static int crossed(uint64_t old,uint64_t time,uint32_t period,uint32_t phase){
    return time>=phase && (old<phase || (time-phase)/period>(old-phase)/period);
}
int dev_raster_advance(DevRaster* r,uint64_t time,uint32_t irq[2]){
    if(!irq || time<r->time)return 0;
    if(time<r->next_irq_edge){
        irq[0]=irq[1]=0;
        r->time=time;
        return 1;
    }
    for(unsigned c=0;c<2;++c){unsigned control=r->control[c],target=compare((uint16_t)control);irq[c]=0;
        if((control&8u) && crossed(r->time,time,FRAME,192u*LINE))irq[c]|=1;
        if((control&16u) && crossed(r->time,time,LINE,c?ARM7_HBLANK_TICK:DEV_ARM9_HBLANK_TICK))irq[c]|=2;
        if((control&32u) && target<263 && crossed(r->time,time,FRAME,target*LINE))irq[c]|=4;
    }
    /* Any control setting can raise an IRQ only at HBlank or a line start.
     * This deadline stays valid across writes to either CPU's DISPSTAT. */
    unsigned phase=(unsigned)(time%LINE);
    unsigned edge=LINE;
    if(phase<DEV_ARM9_HBLANK_TICK)edge=DEV_ARM9_HBLANK_TICK;
    else if(phase<ARM7_HBLANK_TICK)edge=ARM7_HBLANK_TICK;
    unsigned delta=edge-phase;
    r->next_irq_edge=time>UINT64_MAX-delta?UINT64_MAX:time+delta;
    r->time=time;return 1;
}
