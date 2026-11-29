/* Original hardware compatibility model; generated native guest code remains
 * the only CPU execution path. Hardware facts: GBATEK DS Wireless chapters.
 * No upstream wireless implementation or network stack is used. */
#include "dev_wifi.h"
#include <string.h>
#define IO(o) s->io[(o)/2]
#define WIFI_HZ UINT64_C(33513982)
#include "dev_wifi_registers.inc"
static int bb_writable(unsigned i){
    return (i>=1 && i<=12)||(i>=0x13 && i<=0x15)||(i>=0x1b && i<=0x26)||
        (i>=0x28 && i<=0x4c)||(i>=0x4e && i<=0x5c)||(i>=0x62 && i<=0x63)||i==0x65||(i>=0x67 && i<=0x68);
}
static void irq_update(DevWifi* s){
    unsigned line=s->powered && (IO(0x10)&IO(0x12));
    if(line && !s->irq_line)s->irq_pending=1;
    s->irq_line=line!=0;
}
uint32_t dev_wifi_take_irq(DevWifi* s){uint32_t v=s->irq_pending?1u<<24:0;s->irq_pending=0;return v;}
void dev_wifi_reset(DevWifi* s){
    memset(s,0,sizeof(*s));memcpy(s->io,wifi_initial,sizeof(s->io));
    s->bb[0]=0x6d;s->bb[0x64]=0xff;s->random=1;
}
int dev_wifi_address(uint32_t a){return a>=0x04800000 && a<0x04810000;}
int dev_wifi_seed(DevWifi* s,const uint8_t* data,size_t size){
    /* Input is only the already-authorized synthetic radio header 2A..1FF. */
    if(!data || size!=0x1d6 || data[0x40-0x2a]!=3)return 0;
    for(unsigned i=0;i<0x69;++i)if(bb_writable(i))s->bb[i]=data[0x64-0x2a+i];
    memcpy(s->rf,data + 0xce - 0x2a,0x29);return 1;
}
void dev_wifi_power(DevWifi* s,unsigned on){
    s->powered=on!=0;
    if(!on){s->bb_due=s->rf_due=s->wake_due=0;IO(0x15e)=IO(0x180)=0;s->irq_pending=0;}
    irq_update(s);
}
static uint64_t read64(DevWifi* s,unsigned o){
    uint64_t v=0;for(unsigned i=0;i<4;++i)v|=(uint64_t)s->io[o/2+i]<<(16*i);return v;
}
static void write64(DevWifi* s,unsigned o,uint64_t v){for(unsigned i=0;i<4;++i)s->io[o/2+i]=(uint16_t)(v>>(16*i));}
static void beacon_event(DevWifi* s){
    if(!(IO(0xea)&1))return;
    IO(0x10)|=0x4000;IO(0x134)=0xffff;IO(0xb0)&=0xfff2;
    if(!IO(0x88))IO(0x88)=IO(0x8e);
    IO(0x88)=(IO(0x88)-1u)&255u;
}
static void post_count(DevWifi* s,uint64_t elapsed){
    if(!IO(0x134) || !elapsed)return;
    if(elapsed>=IO(0x134)){
        IO(0x134)=0;IO(0x10)|=0x2000;
        if(!(IO(0x38)&2)){IO(0x3c)|=0x200;IO(0x19c)=0x46;IO(0x214)=9;}
    }else IO(0x134)-=(uint16_t)elapsed;
}
static void beacon(DevWifi* s,uint64_t elapsed){
    uint16_t count=IO(0x11c),interval=IO(0x8c);
    if(elapsed && count){
        if(elapsed>=count){post_count(s,count);elapsed-=count;beacon_event(s);
            if(interval && elapsed>=interval && (IO(0xea)&1))beacon_event(s);
            IO(0x11c)=interval?(uint16_t)(interval-elapsed%interval):0;
            post_count(s,interval?elapsed%interval:elapsed);
        }else{IO(0x11c)=(uint16_t)(count-elapsed);post_count(s,elapsed);}
    }else post_count(s,elapsed);
}
/* Earliest shared-clock tick at which dev_wifi_advance could change any state
 * other than the time and microsecond counter: a serial completion, the wake
 * transition, a compare/beacon or pre-beacon crossing, or a TU (1024 us) boundary
 * (post-beacon count). Before it, advancing in one step or in many small steps
 * gives the same state and raises no IRQ (tests/dev_wifi_test.c). Used only by
 * the opt-in native slice scheduler's halted-CPU jump. May return a tick <= time. */
uint64_t dev_wifi_next_event(const DevWifi* s){
    if(s->irq_pending)return s->time;
    if(!s->powered)return UINT64_MAX;
    uint64_t next=UINT64_MAX;
    if(s->bb_due && s->bb_due<next)next=s->bb_due;
    if(s->rf_due && s->rf_due<next)next=s->rf_due;
    if(s->wake_due && s->wake_due<next)next=s->wake_due;
    if((IO(0xe8)&1) && !(IO(0x36)&1)){
        uint64_t before=0,compare=0;
        for(unsigned i=0;i<4;++i){before|=(uint64_t)s->io[0xf8/2+i]<<(16*i);compare|=(uint64_t)s->io[0xf0/2+i]<<(16*i);}
        uint64_t us=1024-before%1024;
        if((IO(0xea)&1) && compare-before && compare-before<us)us=compare-before;
        uint64_t due=(uint64_t)IO(0x11c)*1024-before%1024;
        if(IO(0x11c) && (IO(0xea)&1) && due>IO(0x110) && due-IO(0x110)<us)us=due-IO(0x110);
        /* advance(delta) adds floor((delta*1e6+us_fraction)/WIFI_HZ) microseconds. */
        const uint64_t need=us*WIFI_HZ,ticks=need>s->us_fraction?(need-s->us_fraction+999999u)/1000000u:0;
        if(s->time+ticks<next)next=s->time+ticks;
    }
    return next;
}
static DevWifiResult packet_check(DevWifi* s){
    static const unsigned slots[]={0xa0,0x90,0xa4,0xa8};
    if(!(IO(0x3c)&0x200)){
        for(unsigned i=0;i<4;++i)if((i==1 || (IO(4)&1)) &&
            (IO(0xb0)&(1u<<i)) && (IO(slots[i])&0x8000))return DEV_WIFI_PACKET;
        if((IO(4)&1) && (IO(0x80)&0x8000) && (IO(0x10)&0x4000))return DEV_WIFI_PACKET;
    }
    return DEV_WIFI_OK;
}
DevWifiResult dev_wifi_advance(DevWifi* s,uint64_t ticks){
    if(ticks<s->time)return DEV_WIFI_CLOCK;
    uint64_t delta=ticks-s->time;s->time=ticks;
    if(!s->powered)return DEV_WIFI_OK;
    if(s->bb_due && ticks>=s->bb_due){
        unsigned i=s->bb_command&255;
        if((s->bb_command>>12)==5){if(bb_writable(i))s->bb[i]=(uint8_t)s->bb_data;}
        else IO(0x15c)=s->bb[i];
        IO(0x15e)=0;s->bb_due=0;
    }
    if(s->rf_due && ticks>=s->rf_due){
        unsigned i=(s->rf_data>>8)&63;
        if(s->rf_command==5)s->rf[i]=(uint8_t)s->rf_data;
        else IO(0x17e)=(s->rf_data&0xff00u)|s->rf[i];
        IO(0x180)=0;s->rf_due=0;
    }
    if(s->wake_due && ticks>=s->wake_due){
        IO(0x3c)&=1;IO(0x214)=1;IO(0x19c)=0x94;IO(0x10)|=0x800;s->wake_due=0;
    }
    if((IO(0xe8)&1) && !(IO(0x36)&1)){
        uint64_t fractional=(delta%WIFI_HZ)*1000000+s->us_fraction;
        uint64_t us=delta/WIFI_HZ*1000000+fractional/WIFI_HZ;s->us_fraction=fractional%WIFI_HZ;
        uint64_t before=read64(s,0xf8),after=before+us,compare=read64(s,0xf0);write64(s,0xf8,after);
        if((IO(0xea)&1) && us && (compare-before)!=0 && compare-before<=us)beacon_event(s);
        /* Coarse pre-beacon timing at the crossing advance; no packet RX. */
        uint64_t due=(uint64_t)IO(0x11c)*1024-before%1024;
        if(IO(0x11c) && (IO(0xea)&1) && due>IO(0x110) && us>=due-IO(0x110))IO(0x10)|=0x8000;
        beacon(s,(before%1024+us)/1024);
    }
    irq_update(s);return packet_check(s);
}
static int valid(unsigned cpu,uint32_t a,unsigned n){return cpu==1 && (n==1 || n==2 || n==4) && !(a&(n-1u)) && dev_wifi_address(a) && (uint64_t)a+n<=0x04810000;}
static uint16_t half_read(DevWifi* s,unsigned a){
    a&=0x7fff;
    if(a>=0x4000 && a<0x6000){if(IO(0x220)&3)return 0;return (uint16_t)(s->ram[a-0x4000]|s->ram[a-0x4000+1]<<8);}
    if(a>=0x1000)return 0;
    if(a>=0x300)return 0;
    if(a==0x158)return IO(0x15c);
    if(a==0x15a || a==0x21c)return 0;
    if(a==0xac || a==0xae)return IO(0xb0);
    if(a==0x44){uint16_t v=s->random;s->random=(uint16_t)(((v<<1)|(v>>10))&0x7ffu)^(v&1u);return v;}
    uint16_t v=IO(a);
    if((a>=0x1b0 && a<0x1c0)||a==0x1c4||(a>=0x1d0 && a<0x1e0))IO(a)=0;
    return v;
}
DevWifiResult dev_wifi_read(DevWifi* s,unsigned cpu,uint32_t a,unsigned n,uint32_t* out){
    if(!out || !valid(cpu,a,n))return DEV_WIFI_ACCESS;
    *out=0;if(!s->powered)return DEV_WIFI_OK;
    unsigned off=a&0xffffu;
    uint32_t v=half_read(s,off&~1u);if(n==1)v=(v>>((off&1)*8))&255u;
    if(n==4)v|=(uint32_t)half_read(s,off+2)<<16;
    *out=v;return DEV_WIFI_OK;
}
static DevWifiResult half_write(DevWifi* s,unsigned a,uint16_t v){
    a&=0x7fff;
    if(a>=0x4000 && a<0x6000){if(!(IO(0x220)&3)){s->ram[a-0x4000]=(uint8_t)v;s->ram[a-0x4000+1]=(uint8_t)(v>>8);}return DEV_WIFI_OK;}
    if(a>=0x300)return DEV_WIFI_OK;
    if(a==0x10){IO(a)&=(uint16_t)~v;return DEV_WIFI_OK;}
    if(a==0x21c){IO(0x10)|=v&0xfbff;return DEV_WIFI_OK;}
    if(a==0xac){IO(0xb0)&=(uint16_t)~(v&15);return DEV_WIFI_OK;}
    if(a==0xae){IO(0xb0)|=v&15;return packet_check(s);}
    if(a==0xb4){static const unsigned slots[]={0xa0,0x90,0xa4,0xa8,0,0,0x98,0x94};
        for(unsigned i=0;i<8;++i)if(slots[i] && (v&(1u<<i)))IO(slots[i])&=0x7fff;
        return DEV_WIFI_OK;
    }
    if(a==0x158){
        if((IO(0x36)&1)||(IO(0x168)&0x8000))return DEV_WIFI_OK;
        if(s->bb_due)return DEV_WIFI_BUSY;
        if((v>>12)!=5 && (v>>12)!=6)return v?DEV_WIFI_COMMAND:DEV_WIFI_OK;
        s->bb_command=v;s->bb_data=IO(0x15a);s->bb_due=s->time+34;IO(0x15e)=1;return DEV_WIFI_OK;
    }
    if(a==0x15a){IO(a)=v&255;return DEV_WIFI_OK;}
    if(a==0x17c){
        if(s->rf_due)return DEV_WIFI_BUSY;
        if(v!=5 && v!=6)return v?DEV_WIFI_COMMAND:DEV_WIFI_OK;
        if((IO(0x184)&0x13f)!=0x114)return DEV_WIFI_COMMAND;
        s->rf_command=v;s->rf_data=IO(0x17e);s->rf_due=s->time+34;IO(a)=v;IO(0x180)=1;return DEV_WIFI_OK;
    }
    if(a==4){
        uint16_t old=IO(4);
        if(v&0x4000){static const unsigned reset[]={6,8,0xa,0x18,0x1a,0x1c,0x20,0x22,0x24,0x28,0x2a,0x2c,0x2e,0x50,0x52,0x84,0xbc,0xd0,0xd4,0xe0,0xec,0x194,0x198,0x1a2,0x224,0x230};
            for(unsigned i=0;i<sizeof(reset)/sizeof(reset[0]);++i)IO(reset[i])=wifi_initial[reset[i]/2];
        }
        if(v&0x2000){IO(0x56)=IO(0xc0)=IO(0xc4)=IO(0x1a4)=0;IO(0x278)=15;}
        if((v&1) && !(old&1)){IO(0x34)=2;IO(0x19c)=0x46;IO(0x214)=9;IO(0x27c)=5;}
        if(!(v&1) && (old&1))IO(0x27c)=10;
    }
    if(a==0x3c)IO(a)=(IO(a)&0x300u)|(v&3u);
    else if(wifi_mask[a/2])IO(a)=v&wifi_mask[a/2];
    if(a==0x30){if(v&1)IO(0x54)=IO(0x56);if(v&0x80){IO(0x98)=IO(0x94);IO(0x94)=0;}}
    if(a==0xea && (v&2))beacon_event(s);
    if(a==0x3c && (v&2) && !(IO(0x36)&1) && (IO(4)&1)){IO(a)|=0x300;s->wake_due=s->time+67;}
    if(a==0x40 && (v&0x8000)){
        if(v&1){IO(0x3c)=(IO(0x3c)&3)|0x200;IO(0xb0)=0;IO(0x19c)=0x46;IO(0x214)=9;s->wake_due=0;}
        else IO(0x3c)|=0x300;
    }
    if(a==0x2d0 && !v && (IO(0x3c)&0x100)){IO(0x3c)&=3;IO(0x214)=1;IO(0x19c)=0x94;}
    return packet_check(s);
}
DevWifiResult dev_wifi_write(DevWifi* s,unsigned cpu,uint32_t a,unsigned n,uint32_t v){
    if(!valid(cpu,a,n))return DEV_WIFI_ACCESS;
    if(!s->powered || n==1)return DEV_WIFI_OK;
    DevWifiResult result=half_write(s,a&0xffffu,(uint16_t)v);
    if(result==DEV_WIFI_OK && n==4)result=half_write(s,(a+2)&0xffffu,(uint16_t)(v>>16));
    irq_update(s);return result;
}
