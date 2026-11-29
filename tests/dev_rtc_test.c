#include "dev_rtc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"RTC check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
static DevRtc r;
static void port(uint16_t v){CHECK(dev_rtc_write(&r,1,0x04000138,2,v)==DEV_RTC_OK);}
static void begin(void){port(0x72);port(0x76);}
static void send(uint8_t byte){for(unsigned i=0;i<8;++i){unsigned bit=(byte>>i)&1u;port((uint16_t)(0x74|bit));port((uint16_t)(0x76|bit));}}
static uint8_t receive(void){uint8_t value=0;port(0x66);for(unsigned i=0;i<8;++i){uint32_t v;port(0x64);CHECK(dev_rtc_read(&r,1,0x04000138,2,&v)==DEV_RTC_OK);value|=(uint8_t)((v&1u)<<i);port(0x66);}return value;}
static void write_bytes(uint8_t command,const uint8_t* data,unsigned n){begin();send(command);for(unsigned i=0;i<n;++i)send(data[i]);port(0x72);}
static void read_bytes(uint8_t command,uint8_t* data,unsigned n){begin();send(command);for(unsigned i=0;i<n;++i)data[i]=receive();port(0x72);}
#define RATE 33513982ull
/* Pre-optimization advance retained as the differential oracle. */
static unsigned reference_days(unsigned y,unsigned m){static const unsigned lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};return lengths[m-1]+(m==2 && !(y&3u));}
static uint64_t reference_phase(uint64_t ticks,unsigned hz){return (ticks/RATE)*(2u*hz)+(ticks%RATE)*(2u*hz)/RATE;}
static int reference_frequency_low(uint64_t grid,unsigned mask){for(unsigned i=0;i<5;++i)if((mask&(1u<<i)) && (grid&(1ull<<(4-i))))return 1;return 0;}
static int reference_irq_low(const DevRtc* state){
    unsigned mode=state->status2&15u;if(mode>=8)return (reference_phase(state->time,32768)&1u)!=0;
    if((mode&3u)==1u)return reference_frequency_low(reference_phase(state->time,16),state->alarm[0][2]);
    return (state->status1&0x10u)!=0;
}
static DevRtcResult reference_advance(DevRtc* state,uint64_t time,uint16_t rcnt,uint32_t* irq){
    if(!irq || time<state->time)return DEV_RTC_CLOCK;
    uint64_t elapsed=time/RATE-state->time/RATE;unsigned mode=state->status2&15u;int edge=0;
    if(mode>=8)edge=(reference_phase(time,32768)+1)/2>(reference_phase(state->time,32768)+1)/2;
    else if((mode&3u)==1u){
        uint64_t old=reference_phase(state->time,16),now=reference_phase(time,16),count=now-old;
        if(count>32)count=32;
        for(uint64_t i=1;i<=count;++i)if(!reference_frequency_low(old+i-1,state->alarm[0][2]) && reference_frequency_low(old+i,state->alarm[0][2]))edge=1;
    }
    else if(mode==2 || mode==3 || mode==6 || mode==7)edge=(uint64_t)state->date[6]+elapsed>=60;
    *irq=(edge && (rcnt&0xc140u)==0x8100u)?1u<<7:0;if(edge)state->status1|=0x10u;
    if(elapsed){
        unsigned day_index=0;for(unsigned y=0;y<(unsigned)state->date[0];++y)day_index+=365+!(y&3u);
        for(unsigned m=1;m<(unsigned)state->date[1];++m){
            day_index+=reference_days(state->date[0],m);
        }
        day_index+=state->date[2]-1u;
        uint64_t seconds=state->date[4]*3600u+state->date[5]*60u+state->date[6]+elapsed;
        uint64_t add_days=seconds/86400u;unsigned count=(unsigned)((day_index+add_days)%36525u),year=0,month=1;
        while(count>=365u+!(year&3u)){count-=365u+!(year&3u);++year;}
        while(count>=reference_days(year,month)){count-=reference_days(year,month);++month;}
        state->date[0]=(uint8_t)year;state->date[1]=(uint8_t)month;state->date[2]=(uint8_t)(count+1);
        state->date[3]=(uint8_t)((state->date[3]+add_days)%7u);seconds%=86400u;
        state->date[4]=(uint8_t)(seconds/3600u);state->date[5]=(uint8_t)((seconds/60u)%60u);state->date[6]=(uint8_t)(seconds%60u);
    }
    state->time=time;return DEV_RTC_OK;
}


static void same_rtc(const DevRtc* candidate,const DevRtc* baseline){
    DevRtc a=*candidate,b=*baseline;
    a.next_clock_edge=b.next_clock_edge=0;
    CHECK(!memcmp(&a,&b,sizeof(a)));
    CHECK(dev_rtc_irq_low(candidate)==reference_irq_low(baseline));
}
static void advance_pair(DevRtc* a,DevRtc* b,uint64_t tick,uint16_t gate){
    uint32_t actual=0xdeadbeefu,expected=actual;
    CHECK(dev_rtc_advance(a,tick,gate,&actual)==reference_advance(b,tick,gate,&expected));
    CHECK(actual==expected);same_rtc(a,b);
}
static void write_pair(DevRtc* a,DevRtc* b,uint8_t command,uint8_t value){
    r=*a;write_bytes(command,&value,1);*a=r;
    r=*b;write_bytes(command,&value,1);*b=r;same_rtc(a,b);
}
static void clear_pair(DevRtc* a,DevRtc* b){
    uint8_t actual,expected;
    r=*a;read_bytes(0x86,&actual,1);*a=r;
    r=*b;read_bytes(0x86,&expected,1);*b=r;
    CHECK(actual==expected);same_rtc(a,b);
}
static void deadline_equivalence(void){
    DevRtc a,b;
    dev_rtc_reset(&a);b=a;CHECK(a.next_clock_edge==0);
    advance_pair(&a,&b,0,0x8100);CHECK(a.next_clock_edge==512);
    advance_pair(&a,&b,511,0x8100);CHECK(a.next_clock_edge==512);
    advance_pair(&a,&b,512,0x8100);CHECK(a.next_clock_edge==1023);
    /* Dense ticks exercise both sides of the fastest non-integral boundary.
     * All frequency masks and supported modes retain the original IRQ rules. */
    for(unsigned mode=0;mode<16;++mode)if(mode!=4)for(unsigned mask=0;mask<32;++mask){
        dev_rtc_reset(&a);a.status2=(uint8_t)mode;a.alarm[0][2]=(uint8_t)mask;b=a;
        for(uint64_t tick=0;tick<2050;++tick)advance_pair(&a,&b,tick,(tick&1u)?0x8100:0x8140);
        for(unsigned edge=1;edge<=64;++edge){
            uint64_t tick=(RATE*edge+31u)/32u;
            advance_pair(&a,&b,tick-1,0x8100);advance_pair(&a,&b,tick,0x8100);
            advance_pair(&a,&b,tick+1,0x8100);clear_pair(&a,&b);
        }
    }
    dev_rtc_reset(&a);CHECK(dev_rtc_seed(&a,99,12,31,5,23,59,59));b=a;
    advance_pair(&a,&b,100,0x8100);
    write_pair(&a,&b,0x46,8); /* Frequency-mode change before cached edge. */
    advance_pair(&a,&b,511,0x8100);advance_pair(&a,&b,512,0x8100);
    clear_pair(&a,&b);advance_pair(&a,&b,513,0x8100);
    write_pair(&a,&b,0x46,1);write_pair(&a,&b,0x16,31);
    advance_pair(&a,&b,RATE-1,0x8000);advance_pair(&a,&b,RATE,0x8100);
    write_pair(&a,&b,0x46,2);
    advance_pair(&a,&b,RATE*86401u,0x8100);
    advance_pair(&a,&b,RATE*86401u,0x8100);
    advance_pair(&a,&b,RATE*86401u-1,0x8100);
    CHECK(dev_rtc_advance(&a,a.time+1,0,NULL)==DEV_RTC_CLOCK);same_rtc(&a,&b);
    /* Near-end values exercise a deadline that cannot be represented, including
     * repeated maximum time, backwards time and unchanged output on failure. */
    for(unsigned mode=0;mode<16;++mode)if(mode!=4){
        dev_rtc_reset(&a);a.status2=(uint8_t)mode;a.alarm[0][2]=31;b=a;
        advance_pair(&a,&b,UINT64_MAX-2048u,0x8100);
        for(uint64_t left=2048;left;--left)advance_pair(&a,&b,UINT64_MAX-left+1,0x8100);
        advance_pair(&a,&b,UINT64_MAX,0x8100);advance_pair(&a,&b,UINT64_MAX-1,0x8100);
    }
}

int main(void){
    deadline_equivalence();
    dev_rtc_reset(&r);uint8_t data[7];read_bytes(0x86,data,1);CHECK(data[0]==2);
    read_bytes(0x61,data,1);CHECK(data[0]==2); /* reversed command bit order */
    read_bytes(0xa6,data,7);static const uint8_t initial[]={0,1,1,6,0,0,0};CHECK(!memcmp(data,initial,7));
    uint8_t date[]={0x26,0x11,0x11,3,0x52,0x34,0x56};write_bytes(0x26,date,7);
    read_bytes(0xa6,data,7);CHECK(!memcmp(data,date,7));
    uint8_t reserved[7];memcpy(reserved,date,7);reserved[1]|=0x80;reserved[2]|=0xc0;reserved[3]|=0xf8;reserved[5]|=0x80;reserved[6]|=0x80;
    write_bytes(0x26,reserved,7);read_bytes(0xa6,data,7);CHECK(!memcmp(data,date,7));
    uint32_t irq;CHECK(dev_rtc_advance(&r,33513982ull*5,0x8100,&irq)==DEV_RTC_OK && !irq);
    read_bytes(0xe6,data,3);CHECK(data[0]==0x52 && data[1]==0x35 && data[2]==1);
    uint8_t twelve=0;write_bytes(6,&twelve,1);read_bytes(0xe6,data,3);CHECK(data[0]==0x40); /* noon in12h mode */
    uint8_t time[]={0x41,0x02,0x03};write_bytes(0x66,time,3);CHECK(r.date[4]==13 && r.date[5]==2 && r.date[6]==3);
    uint8_t free_byte=0xa5;write_bytes(0x76,&free_byte,1);read_bytes(0xf6,data,1);CHECK(data[0]==0xa5);
    uint8_t adjust=0x12;write_bytes(0x36,&adjust,1);read_bytes(0xb6,data,1);CHECK(data[0]==0x12);
    dev_rtc_reset(&r);CHECK(dev_rtc_seed(&r,0,2,28,1,23,59,59));
    CHECK(dev_rtc_advance(&r,33513982ull,0x8100,&irq)==DEV_RTC_OK);CHECK(r.date[1]==2 && r.date[2]==29 && r.date[4]==0 && r.date[3]==2);
    CHECK(dev_rtc_advance(&r,33513982ull*(86400+1),0x8100,&irq)==DEV_RTC_OK);CHECK(r.date[1]==3 && r.date[2]==1);
    CHECK(!dev_rtc_seed(&r,1,2,29,0,0,0,0));CHECK(!dev_rtc_seed(&r,0,0,1,0,0,0,0));
    dev_rtc_reset(&r);CHECK(dev_rtc_seed(&r,99,12,31,5,23,59,59));
    CHECK(dev_rtc_advance(&r,33513982ull,0,&irq)==DEV_RTC_OK);CHECK(r.date[0]==0 && r.date[1]==1 && r.date[2]==1 && r.date[3]==6);
    dev_rtc_reset(&r);uint8_t frequency=8,mode=1;write_bytes(0x16,&frequency,1);write_bytes(0x46,&mode,1);
    CHECK(dev_rtc_advance(&r,33513982ull/16+1,0x8100,&irq)==DEV_RTC_OK && irq==(1u<<7));CHECK(dev_rtc_irq_low(&r));
    read_bytes(0x86,data,1);CHECK(data[0]==0x12 && r.status1==2);
    CHECK(dev_rtc_advance(&r,33513982ull/8+1,0x8100,&irq)==DEV_RTC_OK && !irq && !dev_rtc_irq_low(&r));
    CHECK(dev_rtc_advance(&r,33513982ull,0x8000,&irq)==DEV_RTC_OK && !irq); /* GPIO IRQ disabled */
    CHECK(dev_rtc_advance(&r,33513982ull*2,0x8140,&irq)==DEV_RTC_OK && !irq); /* SI direction output */
    CHECK(dev_rtc_advance(&r,33513982ull*2-1,0x8100,&irq)==DEV_RTC_CLOCK);
    dev_rtc_reset(&r);frequency=9;write_bytes(0x16,&frequency,1);write_bytes(0x46,&mode,1);
    for(unsigned step=1;step<=32;++step){
        CHECK(dev_rtc_advance(&r,(33513982ull*step+15)/16,0x8100,&irq)==DEV_RTC_OK);
        unsigned pos=step%16;CHECK((irq!=0)==(pos==1 || pos==3 || pos==5 || pos==7));
    }
    dev_rtc_reset(&r);begin();send(0x46); /* enabling an unimplemented alarm is explicit */
    for(unsigned i=0;i<7;++i){port((uint16_t)(0x74|((0x40u>>i)&1u)));port((uint16_t)(0x76|((0x40u>>i)&1u)));}
    CHECK(dev_rtc_write(&r,1,0x04000138,2,0x74)==DEV_RTC_ALARM);
    dev_rtc_reset(&r);begin();CHECK(dev_rtc_write(&r,1,0x04000138,2,0x64)==DEV_RTC_DIRECTION);
    CHECK(dev_rtc_read(&r,0,0x04000138,2,&irq)==DEV_RTC_ACCESS);CHECK(dev_rtc_write(&r,1,0x04000139,2,0)==DEV_RTC_ACCESS);
    CHECK(dev_rtc_write(&r,1,0x04000138,4,0x12340072)==DEV_RTC_OK);CHECK(dev_rtc_read(&r,1,0x04000138,4,&irq)==DEV_RTC_OK && irq==0x72);
    printf("PASS: %u authored RTC checks\n",checks);return 0;
}
