/* Original DS-compatible S-35180 serial interface from public register specs.
 * Calendar is binary internally; command payloads use BCD. No BIOS/firmware. */
#include "dev_rtc.h"
#include <string.h>
#define RATE 33513982ull
static unsigned days(unsigned y,unsigned m){static const unsigned lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};return lengths[m-1]+(m==2 && !(y&3u));}
int dev_rtc_seed(DevRtc* r,unsigned y,unsigned m,unsigned d,unsigned w,unsigned h,unsigned min,unsigned sec){
    if(y>99 || m<1 || m>12 || d<1 || d>days(y,m) || w>6 || h>23 || min>59 || sec>59)return 0;
    unsigned values[]={y,m,d,w,h,min,sec};for(unsigned i=0;i<7;++i)r->date[i]=(uint8_t)values[i];return 1;
}
void dev_rtc_reset(DevRtc* r){memset(r,0,sizeof(*r));r->status1=2;(void)dev_rtc_seed(r,0,1,1,6,0,0,0);}
int dev_rtc_address(uint32_t a){return a>=0x04000138 && a<0x0400013c;}
static int access(unsigned cpu,uint32_t a,unsigned n){return cpu==1 && dev_rtc_address(a) && (n==1 || n==2 || n==4) && !(a&(n-1));}
DevRtcResult dev_rtc_read(const DevRtc* r,unsigned cpu,uint32_t a,unsigned n,uint32_t* value){
    if(!value || !access(cpu,a,n))return DEV_RTC_ACCESS;
    *value=(r->port>>((a&3u)*8))&(n==4?UINT32_MAX:(1u<<(8*n))-1u);return DEV_RTC_OK;
}
static uint8_t bcd(unsigned x){return (uint8_t)((x/10)*16+x%10);}
static unsigned binary(uint8_t x){return (x&15u)+10*(x>>4);}
static int valid_bcd(uint8_t x){return (x&15u)<10 && (x>>4)<10;}
static uint8_t hour(const DevRtc* r){unsigned h=r->date[4];return (uint8_t)(bcd((r->status1&2u)?h:h%12)|(h>=12?0x40u:0u));}
static unsigned register_number(uint8_t command){unsigned code=(command>>4)&7u;return ((code&1u)<<2)|(code&2u)|((code&4u)>>2);}
static void packet_read(DevRtc* r){
    unsigned reg=register_number(r->command);memset(r->packet,0,sizeof(r->packet));
    if(reg==0){r->packet[0]=r->status1;r->status1&=0x0fu;}
    else if(reg==1)r->packet[0]=r->status2;
    else if(reg==2){for(unsigned i=0;i<7;++i)r->packet[i]=i==4?hour(r):bcd(r->date[i]);}
    else if(reg==3){r->packet[0]=hour(r);r->packet[1]=bcd(r->date[5]);r->packet[2]=bcd(r->date[6]);}
    else if(reg==4){if(r->length==1)r->packet[0]=r->alarm[0][2];else memcpy(r->packet,r->alarm[0],3);}
    else if(reg==5)memcpy(r->packet,r->alarm[1],3);
    else r->packet[0]=reg==6?r->adjust:r->free_value;
}
static DevRtcResult packet_write(DevRtc* r){
    unsigned reg=register_number(r->command);uint8_t v=r->packet[0];
    if(reg==0){if(v&1u){r->status2=r->adjust=r->free_value=0;memset(r->alarm,0,sizeof(r->alarm));}r->status1=v&0x0eu;}
    else if(reg==1){if(v&0x80u)return DEV_RTC_TEST;if((v&0x40u) || (v&15u)==4)return DEV_RTC_ALARM;r->status2=v;}
    else if(reg==2 || reg==3){
        static const uint8_t masks[]={0xff,0x1f,0x3f,7,0x3f,0x7f,0x7f};
        uint8_t date[7];memcpy(date,r->date,7);unsigned start=reg==2?0u:4u;
        for(unsigned i=start;i<7;++i){uint8_t raw=r->packet[i-start],digits=raw&masks[i];
            if(!valid_bcd(digits))return DEV_RTC_DATA;
            unsigned value=binary(digits);
            if(i==4 && !(r->status1&2u)){if(value>11)return DEV_RTC_DATA;value+=(raw&0x40u)?12u:0u;}
            date[i]=(uint8_t)value;
        }
        if(!dev_rtc_seed(r,date[0],date[1],date[2],date[3],date[4],date[5],date[6]))return DEV_RTC_DATA;
    }else if(reg==4){if(r->length==1)r->alarm[0][2]=v;else memcpy(r->alarm[0],r->packet,3);}
    else if(reg==5)memcpy(r->alarm[1],r->packet,3);
    else if(reg==6)r->adjust=v;else r->free_value=v;
    return DEV_RTC_OK;
}
static DevRtcResult received(DevRtc* r,uint8_t byte){
    if(!r->phase){
        if((byte&15u)!=6u && (byte&0xf0u)==0x60u){uint8_t reversed=0;for(unsigned i=0;i<8;++i)reversed=(uint8_t)((reversed<<1)|((byte>>i)&1u));byte=reversed;}
        if((byte&15u)!=6u)return DEV_RTC_COMMAND;
        r->command=byte;unsigned reg=register_number(byte);r->length=(uint8_t)(reg==2?7:reg==3 || reg==5 || (reg==4 && (r->status2&4u))?3:1);
        r->phase=1;r->index=0;if(byte&0x80u)packet_read(r);return DEV_RTC_OK;
    }
    if((r->command&0x80u) || r->index>=r->length)return DEV_RTC_LENGTH;
    r->packet[r->index++]=byte;return r->index==r->length?packet_write(r):DEV_RTC_OK;
}
DevRtcResult dev_rtc_write(DevRtc* r,unsigned cpu,uint32_t a,unsigned n,uint32_t value){
    if(!access(cpu,a,n))return DEV_RTC_ACCESS;
    unsigned shift=(a&3u)*8;uint32_t mask=(n==4?UINT32_MAX:(1u<<(8*n))-1u)<<shift;
    uint16_t next=(uint16_t)((r->port&~mask)|((value<<shift)&mask));unsigned out=r->port&1u;
    if((next&4u) && !(r->port&4u)){r->phase=r->bit=r->index=r->accumulator=0;}
    else if((next&4u) && (r->port&2u) && !(next&2u)){
        if(next&0x10u){r->accumulator|=(uint8_t)((next&1u)<<r->bit);
            if(++r->bit==8){r->bit=0;DevRtcResult result=received(r,r->accumulator);r->accumulator=0;if(result!=DEV_RTC_OK)return result;}}
        else{
            if(!r->phase || !(r->command&0x80u))return DEV_RTC_DIRECTION;
            if(r->index>=r->length)return DEV_RTC_LENGTH;
            out=(r->packet[r->index]>>r->bit)&1u;if(++r->bit==8){r->bit=0;++r->index;}
        }
    }
    r->port=(next&0x10u)?next:(uint16_t)((next&0xfffeu)|out);return DEV_RTC_OK;
}
static uint64_t phase(uint64_t ticks,unsigned hz){return (ticks/RATE)*(2u*hz)+(ticks%RATE)*(2u*hz)/RATE;}
static int frequency_low(uint64_t grid,unsigned mask){for(unsigned i=0;i<5;++i)if((mask&(1u<<i)) && (grid&(1ull<<(4-i))))return 1;return 0;}
int dev_rtc_irq_low(const DevRtc* r){
    unsigned mode=r->status2&15u;if(mode>=8)return (phase(r->time,32768)&1u)!=0;
    if((mode&3u)==1u)return frequency_low(phase(r->time,16),r->alarm[0][2]);
    return (r->status1&0x10u)!=0;
}
DevRtcResult dev_rtc_advance(DevRtc* r,uint64_t time,uint16_t rcnt,uint32_t* irq){
    if(!irq || time<r->time)return DEV_RTC_CLOCK;
    /* Every supported frequency edge and calendar second lies on the fastest
     * 32768 Hz half-cycle grid. Register writes cannot move that grid. Keep the
     * observable absolute time current even when no clock edge is possible. */
    if(time<r->next_clock_edge){r->time=time;*irq=0;return DEV_RTC_OK;}
    uint64_t elapsed=time/RATE-r->time/RATE;unsigned mode=r->status2&15u;int edge=0;
    if(mode>=8)edge=(phase(time,32768)+1)/2>(phase(r->time,32768)+1)/2;
    else if((mode&3u)==1u){
        uint64_t old=phase(r->time,16),now=phase(time,16),count=now-old;
        if(count>32)count=32;
        for(uint64_t i=1;i<=count;++i)if(!frequency_low(old+i-1,r->alarm[0][2]) && frequency_low(old+i,r->alarm[0][2]))edge=1;
    }
    else if(mode==2 || mode==3 || mode==6 || mode==7)edge=(uint64_t)r->date[6]+elapsed>=60;
    *irq=(edge && (rcnt&0xc140u)==0x8100u)?1u<<7:0;if(edge)r->status1|=0x10u;
    if(elapsed){
        unsigned day_index=0;for(unsigned y=0;y<(unsigned)r->date[0];++y)day_index+=365+!(y&3u);
        for(unsigned m=1;m<(unsigned)r->date[1];++m){
            day_index+=days(r->date[0],m);
        }
        day_index+=r->date[2]-1u;
        uint64_t seconds=r->date[4]*3600u+r->date[5]*60u+r->date[6]+elapsed;
        uint64_t add_days=seconds/86400u;unsigned count=(unsigned)((day_index+add_days)%36525u),year=0,month=1;
        while(count>=365u+!(year&3u)){count-=365u+!(year&3u);++year;}
        while(count>=days(year,month)){count-=days(year,month);++month;}
        r->date[0]=(uint8_t)year;r->date[1]=(uint8_t)month;r->date[2]=(uint8_t)(count+1);
        r->date[3]=(uint8_t)((r->date[3]+add_days)%7u);seconds%=86400u;
        r->date[4]=(uint8_t)(seconds/3600u);r->date[5]=(uint8_t)((seconds/60u)%60u);r->date[6]=(uint8_t)(seconds%60u);
    }
    r->time=time;
    /* Work within one second so multiplication and ceil division cannot
     * overflow. Saturation uses a strict-before gate, including repeated MAX. */
    uint64_t fraction=time%RATE;
    uint64_t grid=fraction*65536u/RATE;
    uint64_t offset=((grid+1u)*RATE+65535u)/65536u;
    uint64_t delta=offset-fraction;
    r->next_clock_edge=delta>UINT64_MAX-time?UINT64_MAX:time+delta;
    return DEV_RTC_OK;
}
