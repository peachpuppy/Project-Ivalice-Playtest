/* Original ARM7 sound initialization latches from public register descriptions.
 * Used as masked write/partial-access shadow beside the external sound mixer. */
#include "dev_sound.h"
#include <string.h>
void dev_sound_reset(DevSound* s){memset(s,0,sizeof(*s));s->power=1;s->registers[0x104/4]=0x200;}
int dev_sound_address(uint32_t a){return (a>=0x04000400 && a<0x04000520) || (a>=0x04000304 && a<0x04000308);}
static int access(unsigned cpu,uint32_t a,unsigned n){
    return cpu==1 && dev_sound_address(a) && (n==1 || n==2 || n==4) && !(a&(n-1));
}
static uint32_t mask(unsigned off){
    if(off<0x100){switch(off&15u){case 0:return 0xff7f837f;case 4:return 0x07fffffc;case 8:return UINT32_MAX;default:return 0x003fffff;}}
    switch(off){case 0x100:return 0xbf7f;case 0x104:return 0x3ff;case 0x108:return 0x8f8f;
    case 0x110:case 0x118:return 0x07fffffc;case 0x114:case 0x11c:return 0xffff;default:return 0;}
}
DevSoundResult dev_sound_read(const DevSound* s,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return DEV_SOUND_ACCESS;
    uint32_t v;
    if(a<0x04000400)v=s->power;
    else{
        unsigned off=(a-0x04000400u)&~3u;v=s->registers[off/4];
        if((off<0x100 && (off&15u)) || off==0x114 || off==0x11c)v=0; /* write-only ports */
    }
    unsigned shift=(a&3u)*8;uint32_t bits=n==4?UINT32_MAX:(1u<<(8*n))-1u;
    *value=(v>>shift)&bits;return DEV_SOUND_OK;
}
DevSoundResult dev_sound_write(DevSound* s,unsigned cpu,uint32_t a,unsigned n,uint32_t value){
    if(!access(cpu,a,n))return DEV_SOUND_ACCESS;
    unsigned shift=(a&3u)*8;uint32_t bits=(n==4?UINT32_MAX:(1u<<(8*n))-1u)<<shift;
    uint32_t* target;uint32_t allowed;unsigned off=0;
    if(a<0x04000400){target=&s->power;allowed=3;}
    else{off=(a-0x04000400u)&~3u;target=&s->registers[off/4];allowed=mask(off);}
    uint32_t next=((*target&~bits)|((value<<shift)&bits))&allowed;
    *target=next;return DEV_SOUND_OK;
}
