/* Original development adapter; ARM DDI0201D sections2.3 and5.2.
 * Caches/write buffer are immediately coherent. MPU configuration is retained,
 * but access permissions are NOT enforced in this privileged bring-up profile. */
#include "dev_cp15.h"
#include <string.h>
static uint64_t area(uint32_t r){return 512ull<<((r>>1)&31u);}
static int valid_region(uint32_t r,unsigned instruction){
    unsigned n=(r>>1)&31u;
    if(n<3 || n>23 || (r&0xfc1u))return 0;
    uint64_t base=r&0xfffff000u;
    return (!instruction || !base) && !(base&(area(r)-1));
}
void dev_cp15_reset(DevCp15* s){memset(s,0,sizeof(*s));s->control=0x2078;s->region[0]=0x027c000a;s->region[1]=0xc;}
static uint32_t* reg(DevCp15* s,uint32_t n,uint32_t m,uint32_t o){
    if(n==1 && m==0 && o==0)return &s->control;
    if(n==2 && m==0 && o<2)return &s->cacheable[o];
    if(n==3 && m==0 && o==0)return &s->bufferable;
    if(n==5 && m==0 && o<4)return &s->permission[o&1u];
    if(n==6 && m<8 && o==0)return &s->mpu[m];
    if(n==9 && m==0 && o<2)return &s->lockdown[o];
    if(n==9 && m==1 && o<2)return &s->region[o];
    return NULL;
}
DevCp15Result dev_cp15_read(DevCp15* s,unsigned cpu,uint32_t cp,uint32_t op1,uint32_t n,uint32_t m,uint32_t o,uint32_t* v){
    if(cpu || cp!=15 || op1)return DEV_CP15_UNKNOWN;
    uint32_t* p=reg(s,n,m,o);
    if(n==6 && m<8 && o==1)p=&s->mpu[m];
    if(!p)return DEV_CP15_UNKNOWN;
    if(n==5 && o<2){*v=0;for(unsigned i=0;i<8;++i)*v|=((*p>>(i*4))&3u)<<(i*2);}
    else *v=*p;
    return DEV_CP15_OK;
}
DevCp15Result dev_cp15_write(DevCp15* s,unsigned cpu,uint32_t cp,uint32_t op1,uint32_t n,uint32_t m,uint32_t o,uint32_t v){
    if(cpu || cp!=15 || op1)return DEV_CP15_UNKNOWN;
    if((n==7 && m==0 && o==4) || (n==15 && m==8 && o==2))return DEV_CP15_WFI;
    if(n==7){
        if(((m==5 || m==6) && o<=1) || (m==13 && o==1) ||
           ((m==10 || m==14) && (o==1 || o==2)) || (m==10 && o==4))return DEV_CP15_OK;
        return DEV_CP15_UNKNOWN;
    }
    uint32_t* p=reg(s,n,m,o);if(!p)return DEV_CP15_UNKNOWN;
    /* Endianness and pre-v5 load-PC behavior are not implemented. */
    if(n==1 && (v&~0x000f707du))return DEV_CP15_CONTROL;
    if(n==9 && m==1 && !valid_region(v,o))return DEV_CP15_REGION;
    if(n==5 && o<2){*p=0;for(unsigned i=0;i<8;++i)*p|=((v>>(i*2))&3u)<<(i*4);}
    else *p=v;
    return DEV_CP15_OK;
}
uint8_t* dev_cp15_resolve(DevCp15* s,unsigned cpu,uint32_t a,DevAccess access,size_t* length){
    if(cpu)return NULL;
    /* ITCM wins overlap; load mode suppresses fetch/read but not writes. */
    for(int i=1;i>=0;--i){
        unsigned enable=i?18u:16u,load=i?19u:17u;
        if(!(s->control&(1u<<enable)) || (!i && access==DEV_FETCH) ||
           ((s->control&(1u<<load)) && access!=DEV_DATA_WRITE))continue;
        uint64_t base=i?0:s->region[0]&0xfffff000u,size=area(s->region[i]);
        if((uint64_t)a<base || (uint64_t)a>=base+size)continue;
        size_t physical=i?sizeof(s->itcm):sizeof(s->dtcm);
        size_t offset=(size_t)((uint64_t)a-base)&(physical-1);
        uint64_t remaining=base+size-a;
        *length=physical-offset;if(remaining<*length)*length=(size_t)remaining;
        return (i?s->itcm:s->dtcm)+offset;
    }
    return NULL;
}
