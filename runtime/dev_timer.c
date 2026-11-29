/* Original portable counters from GBATEK DS/GBA timer register descriptions.
 * Instruction-boundary updates and per-timer prescaler phase are approximate. */
#include "dev_timer.h"
#include <string.h>
void dev_timer_reset(DevTimer* s){memset(s,0,sizeof(*s));}
int dev_timer_address(uint32_t a){return a>=0x04000100 && a<0x04000110;}
static int access(unsigned cpu,uint32_t a,unsigned n){
    return cpu<2 && dev_timer_address(a) && (n==1 || n==2 || n==4) && !(a&(n-1)) && (a&3u)+n<=4;
}
int dev_timer_read(const DevTimer* s,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return 0;
    const DevTimerChannel* t=&s->channel[cpu][(a-0x04000100)/4];
    uint32_t v=t->counter|((uint32_t)t->control<<16);
    *value=(v>>((a&3u)*8))&(n==4?0xffffffffu:(1u<<(8*n))-1u);return 1;
}
int dev_timer_write(DevTimer* s,unsigned cpu,uint32_t a,unsigned n,uint32_t value){
    if(!access(cpu,a,n))return 0;
    unsigned ch=(a-0x04000100)/4;DevTimerChannel* t=&s->channel[cpu][ch];
    uint32_t mask=(n==4?0xffffffffu:(1u<<(8*n))-1u)<<((a&3u)*8);
    uint32_t v=t->reload|((uint32_t)t->control<<16);
    v=(v&~mask)|((value<<((a&3u)*8))&mask);
    unsigned next=(v>>16)&(ch?0xc7u:0xc3u);
    t->reload=(uint16_t)v;
    if(!(t->control&0x80u) && (next&0x80u))t->counter=t->reload;
    if((t->control^next)&0x87u)t->fraction=0;
    t->control=(uint16_t)next;return 1;
}
static uint64_t increment(DevTimerChannel* t,uint64_t ticks){
    uint64_t first=0x10000u-t->counter;
    if(ticks<first){t->counter=(uint16_t)(t->counter+ticks);return 0;}
    ticks-=first;uint64_t period=0x10000u-t->reload;
    t->counter=(uint16_t)(t->reload+ticks%period);return 1+ticks/period;
}
int dev_timer_advance(DevTimer* s,unsigned cpu,uint64_t now,uint32_t* irq){
    if(cpu>1 || !irq || now<s->last[cpu])return 0;
    uint64_t elapsed=now-s->last[cpu],overflows=0;s->last[cpu]=now;*irq=0;
    const unsigned shifts[4]={0,6,8,10};
    for(unsigned ch=0;ch<4;++ch){
        DevTimerChannel* t=&s->channel[cpu][ch];uint64_t ticks=0;
        if(!(t->control&0x80u)){overflows=0;continue;}
        if(t->control&4u)ticks=overflows;
        else{
            unsigned shift=shifts[t->control&3u],mask=(1u<<shift)-1u;
            unsigned phase=(unsigned)(elapsed&mask)+t->fraction;
            ticks=(elapsed>>shift)+(phase>>shift);t->fraction=phase&mask;
        }
        overflows=increment(t,ticks);
        if(overflows && (t->control&0x40u))*irq|=1u<<(3+ch);
    }
    return 1;
}
