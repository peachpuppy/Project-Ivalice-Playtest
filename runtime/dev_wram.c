/* Original WRAM mapping from GBATEK, DS Memory Control - WRAM. */
#include "dev_wram.h"
int dev_wram_address(unsigned cpu,unsigned control,uint32_t a,size_t n,uint32_t* physical){
    if(cpu>1 || control>3 || a<0x03000000 || a>=0x04000000 || !n)return 0;
    uint32_t base=0x03000000,mask=0x7fff,bank=0;
    if(cpu && (a>=0x03800000 || control==0)){base=0x03800000;mask=0xffff;}
    else if(control==1 || control==2){mask=0x3fff;bank=((control==1 && !cpu) || (control==2 && cpu))?0x4000:0;}
    else if(!cpu && control==3)return 0;
    uint32_t offset=a&mask;
    if(n>(size_t)mask+1-offset || (uint64_t)a+n>0x04000000ull)return 0;
    *physical=base+bank+offset;return 1;
}
