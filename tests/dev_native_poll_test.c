/* Exact poll-loop step (dev_native_poll.c) against a hand-written model of
 * the reference scheduler running "ldr; tst; bne" one instruction per turn.
 * Authored data only. For each case the model records the clock of every
 * device read and the state at the first instruction boundary where the
 * reference scheduler would hand the turn to the other CPU or reach a device
 * bound; the step must stop at exactly that boundary with identical
 * registers, flags, clock, last turn start and read clocks. */
#include "dev_native_poll.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native poll check failed line %d: %s\n",__LINE__,#x);exit(1);}}while(0)
typedef struct Device {uint64_t ready_at,stop_at;unsigned arm7;uint64_t reads[4096];unsigned count;uint32_t base;} Device;
static uint32_t device_value(Device* d,uint64_t c){
    const uint64_t tick=d->arm7?c:c/2u;
    return tick>=d->ready_at?(d->base&~0x08000000u):(d->base|0x08000000u);
}
static uint32_t step_read(void* context,uint64_t c,unsigned* stop_after){
    Device* d=(Device*)context;if(d->count<4096)d->reads[d->count]=c;++d->count;
    *stop_after=(d->arm7?c:c/2u)>=d->stop_at;return device_value(d,c);
}
/* Reference: the scheduler gives the stepped CPU a turn while its clock is
 * behind the other CPU's (ARM9 wins ties on an even cycle count). */
static int reference_turn(unsigned arm7,uint64_t c,uint64_t other,unsigned other_done){
    if(other_done)return 1;
    if(!arm7)return c/2u<other || (c/2u==other && !(c&1u));
    return other/2u>c || (other/2u==c && (other&1u));
}
typedef struct State {uint32_t r[16],cpsr;uint64_t c,last;unsigned retired,stop;} State;
static void reference_from(const DevPollLoop* loop,const DevPollCosts* k,State* s,Device* d,uint64_t other,unsigned other_done,uint64_t device_tick,unsigned arm7,unsigned start){
    unsigned pc=start;s->retired=0;s->last=s->c;s->stop=0;
    const uint32_t mask=loop->mask_reg?s->r[loop->mask_reg-1u]:loop->mask;   /* tst rV,#imm or tst rV,rM */
    for(;;){
        if(s->retired){
            if(!reference_turn(arm7,s->c,other,other_done)){s->stop=1;break;}
            if((arm7?s->c:s->c/2u)>=device_tick){s->stop=2;break;}
            s->last=s->c;
        }
        if(pc==0){
            if(d->count<4096)d->reads[d->count]=s->c;++d->count;
            s->r[loop->value_reg]=device_value(d,s->c);
            const int asked=(arm7?s->c:s->c/2u)>=d->stop_at;
            s->c+=k->load;++s->retired;pc=1;
            if(!(s->r[loop->value_reg]&mask)){s->stop=3;break;}
            if(asked){s->stop=4;break;}
        }else if(pc==1){
            const uint32_t v=s->r[loop->value_reg]&mask;
            uint32_t f=s->cpsr&0x10000000u;                     /* V kept */
            if(v&0x80000000u)f|=0x80000000u;
            if(!v)f|=0x40000000u;
            if(loop->carry==1 || (loop->carry==2 && (s->cpsr&0x20000000u)))f|=0x20000000u;
            s->cpsr=(s->cpsr&0x0fffffffu)|f;s->c+=k->test;++s->retired;pc=2;
        }else{
            CHECK(!(s->cpsr&0x40000000u));                       /* bne taken: Z clear */
            s->c+=k->branch;++s->retired;pc=0;
        }
    }
    s->r[15]=loop->head+4u*pc;
}
static void reference(const DevPollLoop* loop,const DevPollCosts* k,State* s,Device* d,uint64_t other,unsigned other_done,uint64_t device_tick,unsigned arm7){
    reference_from(loop,k,s,d,other,other_done,device_tick,arm7,0u);
}
/* ---- the G3X_GetClipMtx retry loop ---- */
static uint32_t stack_mem[2][64];static uint32_t stack_base=0x027E3F00u;
static unsigned mem_side;
static uint32_t* slot(uint32_t a){CHECK(a>=stack_base && a<stack_base+256u && !(a&3u));return &stack_mem[mem_side][(a-stack_base)/4u];}
static uint32_t clip_load(void* context,uint32_t a){(void)context;return *slot(a);}
static void clip_store(void* context,uint32_t a,uint32_t v){(void)context;*slot(a)=v;}
static void clip_reference(const DevClipCosts* k,State* s,Device* d,uint64_t other,unsigned other_done,uint64_t device_tick){
    static const uint32_t pcs[11]={0x020B2EC8u,0x020B2ECCu,0x02004F78u,0x02004F7Cu,0x02004F80u,0x02004F84u,0x02004F88u,0x02004F8Cu,0x02004F90u,0x020B2ED0u,0x020B2ED4u};
    unsigned i=0;s->retired=0;s->last=s->c;s->stop=0;mem_side=0;
    for(;;){
        if(s->retired){
            if(!reference_turn(0,s->c,other,other_done)){s->stop=1;break;}
            if(s->c/2u>=device_tick){s->stop=2;break;}
            s->last=s->c;
        }
        const unsigned op=i;
        if(op==0){s->r[0]=s->r[4];i=1;}
        else if(op==1){s->r[14]=0x020B2ED0u;i=2;}
        else if(op==2){*slot(s->r[13]-8u)=s->r[3];*slot(s->r[13]-4u)=s->r[14];s->r[13]-=8u;
            i=3;}
        else if(op==3){s->r[2]=0x04000600u;i=4;}
        else if(op==4){s->r[1]=s->r[0];i=5;}
        else if(op==5){
            if(d->count<4096)d->reads[d->count]=s->c;++d->count;
            s->r[0]=device_value(d,s->c);const int asked=s->c/2u>=d->stop_at;
            s->c+=k->op[op];++s->retired;i=6;
            if(!(s->r[0]&0x08000000u)){s->stop=3;break;}
            if(asked){s->stop=4;break;}
            continue;
        }
        else if(op==6){const uint32_t v=s->r[0]&0x08000000u;s->cpsr=(s->cpsr&0x1fffffffu)|(v?0u:0x40000000u);i=7;}
        else if(op==7){CHECK(!(s->cpsr&0x40000000u));s->r[0]=~0u;i=8;}
        else if(op==8){
            s->r[3]=*slot(s->r[13]);const uint32_t pc=*slot(s->r[13]+4u);s->r[13]+=8u;s->c+=k->op[op];++s->retired;
            if(pc!=0x020B2ED0u){s->r[15]=pc&~1u;if(pc&1u)s->cpsr|=0x20u;s->stop=4;return;}
            i=9;continue;
        }
        else if(op==9){const uint32_t a=s->r[0],res=a-0u;
            s->cpsr=(s->cpsr&0x0fffffffu)|(res&0x80000000u)|(res?0u:0x40000000u)|0x20000000u;i=10;}
        else{CHECK(!(s->cpsr&0x40000000u));i=0;}
        s->c+=k->op[op];++s->retired;
    }
    s->r[15]=pcs[i];
}
static uint64_t seed=0x2545f4914f6cdd1dull;
static uint32_t next(void){seed=seed*6364136223846793005ull+1442695040888963407ull;return (uint32_t)(seed>>32);}
int main(void){
    unsigned long long cases=0,stops[5]={0},reg_cases=0;
    for(unsigned n=0;n<300000;++n){
        const unsigned arm7=next()&1u;
        DevPollLoop loop;loop.head=0x02004D6Cu;loop.value_reg=next()%4u;loop.address_reg=4u+next()%4u;
        loop.address=0x04000600u;loop.mask=0x08000000u;loop.carry=next()%3u;loop.offset=0u;loop.mask_reg=0u;
        /* A third of the cases: the RAM-flag shape, tst with a mask register (carry unchanged). */
        const unsigned reg_mask=(next()%3u)==0;
        if(reg_mask){loop.mask_reg=1u+8u+next()%4u;loop.carry=2u;}
        DevPollCosts k;k.load=1+next()%4u;k.test=1+next()%2u;k.branch=1+next()%3u;
        const uint64_t c0=1000+next()%5000u;
        const uint64_t tick0=arm7?c0:c0/2u;
        /* The other CPU at, behind or ahead of us, sometimes finished. */
        const unsigned other_done=(next()%10u)==0;
        uint64_t other=arm7?2u*tick0+(next()%400u):tick0+(next()%300u);
        if(!(next()%5)){other=arm7?2u*tick0:tick0;}
        uint64_t device_tick=(next()&1u)?tick0+next()%400u:UINT64_MAX;
        Device d1,d2;memset(&d1,0,sizeof(d1));
        d1.arm7=arm7;d1.base=next();d1.ready_at=tick0+next()%500u;d1.stop_at=(next()%8u)?UINT64_MAX:tick0+next()%300u;
        if(!(next()%10))d1.ready_at=tick0;                         /* ready on the first read */
        d2=d1;
        State want;for(unsigned i=0;i<16;++i)want.r[i]=next();want.r[loop.address_reg]=loop.address;want.r[15]=loop.head;
        if(reg_mask){                                              /* mask with bit 27, sometimes extra bits or only other bits */
            const unsigned kind=next()%4u;
            want.r[loop.mask_reg-1u]=kind==0?0x08000000u:kind==1?(0x08000000u|(next()&0xF7FFFFFFu)):kind==2?(next()&0xF7FFFFFFu):0u;
            /* With bits other than 27 the read may never become ready: like the RAM flag in a slice, only a bound ends the loop. */
            if((kind==1 || kind==2) && device_tick==UINT64_MAX)device_tick=tick0+next()%400u;
        }
        want.cpsr=(next()&0xf0000000u)|0x1fu;want.c=c0;
        State got=want;
        reference(&loop,&k,&want,&d1,other,other_done,device_tick,arm7);
        DevPollBounds b;b.other_cycles=other;b.other_done=other_done;b.arm7=arm7;b.device_tick=device_tick;
        uint64_t c=got.c,last=0;
        const unsigned retired=dev_native_poll_step(&loop,&k,got.r,&got.cpsr,&c,&last,&b,step_read,&d2);
        CHECK(retired==want.retired && retired>=1);
        CHECK(b.stop==want.stop && c==want.c && last==want.last);
        CHECK(!memcmp(got.r,want.r,sizeof(want.r)) && got.cpsr==want.cpsr);
        CHECK(d1.count==d2.count && !memcmp(d1.reads,d2.reads,sizeof(uint64_t)*(d1.count<4096?d1.count:4096)));
        ++cases;++stops[b.stop];reg_cases+=reg_mask;
    }
    /* Held reads (IVALICE_DEV_NATIVE_WAIT_JUMP): inside a slice (other CPU done for the
     * step) with a device whose value is the same at every read up to the bound, the
     * held step must equal the reference exactly while reading the device once. */
    unsigned long long held_cases=0,held_skipped=0,held_stops[5]={0};
    for(unsigned n=0;n<300000;++n){
        const unsigned arm7=next()&1u;
        DevPollLoop loop;loop.head=0x0200DFF4u;loop.value_reg=next()%4u;loop.address_reg=4u+next()%4u;
        loop.address=0x021209D0u;loop.mask=0x08000000u;loop.carry=next()%3u;loop.offset=0u;loop.mask_reg=0u;
        const unsigned reg_mask=next()&1u;
        if(reg_mask){loop.mask_reg=1u+8u+next()%4u;loop.carry=2u;}
        DevPollCosts k;k.load=1+next()%4u;k.test=1+next()%3u;k.branch=1+next()%3u;
        if(!(next()%4)){k.load=k.test=k.branch=1u;}                  /* the measured game costs */
        const uint64_t c0=1000+next()%5000u+((uint64_t)(next()%4u)<<40),tick0=arm7?c0:c0/2u;
        /* Slice bound: 0..200 ticks ahead, sometimes already reached. */
        uint64_t device_tick=tick0+next()%200u;
        if(!(next()%16))device_tick=tick0;
        Device d1,d2;memset(&d1,0,sizeof(d1));
        d1.arm7=arm7;d1.base=next();d1.stop_at=UINT64_MAX;
        const unsigned ready=(next()%8u)==0;                         /* ready on the first read, else busy throughout */
        d1.ready_at=ready?tick0:UINT64_MAX;
        d2=d1;
        State want;for(unsigned i=0;i<16;++i)want.r[i]=next();want.r[loop.address_reg]=loop.address;want.r[15]=loop.head;
        if(reg_mask)want.r[loop.mask_reg-1u]=0x08000000u|(next()&0x0000FFFFu);
        want.cpsr=(next()&0xf0000000u)|0x1fu;want.c=c0;
        State got=want;
        reference(&loop,&k,&want,&d1,0,1u,device_tick,arm7);
        DevPollBounds b;b.other_cycles=0;b.other_done=1u;b.arm7=arm7;b.device_tick=device_tick;
        uint64_t c=got.c,last=0;unsigned long long reused=0;
        const unsigned retired=dev_native_poll_step_held(&loop,&k,got.r,&got.cpsr,&c,&last,&b,step_read,&d2,&reused);
        CHECK(retired==want.retired && retired>=1);
        CHECK(b.stop==want.stop && c==want.c && last==want.last);
        CHECK(!memcmp(got.r,want.r,sizeof(want.r)) && got.cpsr==want.cpsr);
        CHECK(d2.count==1u && d2.reads[0]==c0 && reused+1u==d1.count);   /* one real read, at the step's start */
        ++held_cases;held_skipped+=reused;++held_stops[b.stop];
    }
    CHECK(held_stops[2]>0 && held_stops[3]>0 && held_skipped>0);
    /* With a value that stays busy, the plain step and the held step agree; a read
     * that asks to stop is never held. */
    for(unsigned n=0;n<20000;++n){
        DevPollLoop loop;loop.head=0x02004D6Cu;loop.value_reg=0u;loop.address_reg=2u;loop.address=0x04000600u;
        loop.mask=0x08000000u;loop.carry=0u;loop.offset=0u;loop.mask_reg=0u;
        DevPollCosts k;k.load=1+next()%3u;k.test=1;k.branch=1+next()%3u;
        const uint64_t c0=4000+next()%1000u;
        Device d1,d2;memset(&d1,0,sizeof(d1));d1.base=next();d1.ready_at=UINT64_MAX;d1.stop_at=(next()&1u)?c0/2u:UINT64_MAX;d2=d1;
        State a,h;for(unsigned i=0;i<16;++i)a.r[i]=next();a.r[2]=loop.address;a.r[15]=loop.head;a.cpsr=0x1fu;a.c=c0;a.last=0;a.retired=a.stop=0;h=a;
        DevPollBounds b1,b2;b1.other_cycles=b2.other_cycles=0;b1.other_done=b2.other_done=1u;b1.arm7=b2.arm7=0;
        b1.device_tick=b2.device_tick=c0/2u+next()%100u;
        uint64_t ca=a.c,cb=h.c,la=0,lb=0;unsigned long long reused=0;
        const unsigned ra=dev_native_poll_step(&loop,&k,a.r,&a.cpsr,&ca,&la,&b1,step_read,&d1);
        const unsigned rb=dev_native_poll_step_held(&loop,&k,h.r,&h.cpsr,&cb,&lb,&b2,step_read,&d2,&reused);
        CHECK(ra==rb && ca==cb && la==lb && b1.stop==b2.stop && !memcmp(a.r,h.r,sizeof(a.r)) && a.cpsr==h.cpsr);
        CHECK(d1.count==d2.count+reused);
        if(d1.stop_at!=UINT64_MAX)CHECK(reused==0 && b2.stop==4);
    }
    /* Mid-pass entry (a slice that starts at the tst or the bne): same as the reference
     * entered there, with one real read at most; refused entries change nothing. */
    unsigned long long from_cases=0,from_refused=0;
    for(unsigned n=0;n<200000;++n){
        const unsigned arm7=next()&1u,start=1u+(next()&1u);
        DevPollLoop loop;loop.head=0x02004D6Cu;loop.value_reg=next()%4u;loop.address_reg=4u+next()%4u;
        loop.address=0x04000600u;loop.mask=0x08000000u;loop.carry=next()%3u;loop.offset=0u;loop.mask_reg=0u;
        if(next()&1u){loop.mask_reg=1u+8u+next()%4u;loop.carry=2u;}
        DevPollCosts k;k.load=1+next()%4u;k.test=1+next()%3u;k.branch=1+next()%3u;
        const uint64_t c0=1000+next()%5000u,tick0=arm7?c0:c0/2u;
        uint64_t device_tick=tick0+next()%200u;
        if(!(next()%16))device_tick=tick0;
        Device d1,d2;memset(&d1,0,sizeof(d1));
        d1.arm7=arm7;d1.base=next();d1.stop_at=UINT64_MAX;d1.ready_at=(next()%8u)==0?tick0:UINT64_MAX;d2=d1;
        State want;for(unsigned i=0;i<16;++i)want.r[i]=next();want.r[loop.address_reg]=loop.address;want.r[15]=loop.head+4u*start;
        if(loop.mask_reg)want.r[loop.mask_reg-1u]=0x08000000u|(next()&0x0000FFFFu);
        const uint32_t mask=loop.mask_reg?want.r[loop.mask_reg-1u]:loop.mask;
        want.r[loop.value_reg]=next();                                 /* the value the last read left */
        if(next()%4u)want.r[loop.value_reg]|=0x08000000u;else want.r[loop.value_reg]&=~mask;
        want.cpsr=(next()&0xf0000000u)|0x1fu;
        if(start==2 && (next()%4u)){want.cpsr&=~0x40000000u;}       /* mostly a taken bne */
        want.c=c0;
        State got=want;
        DevPollBounds b;b.other_cycles=0;b.other_done=1u;b.arm7=arm7;b.device_tick=device_tick;
        uint64_t c=got.c,last=0;unsigned long long reused=0;
        const unsigned retired=dev_native_poll_step_from(&loop,&k,start,got.r,&got.cpsr,&c,&last,&b,step_read,&d2,&reused);
        const int ok=start==1?(want.r[loop.value_reg]&mask)!=0:!(want.cpsr&0x40000000u);
        if(!ok){CHECK(retired==0 && c==c0 && !memcmp(got.r,want.r,sizeof(want.r)) && got.cpsr==want.cpsr && d2.count==0);++from_refused;continue;}
        reference_from(&loop,&k,&want,&d1,0,1u,device_tick,arm7,start);
        CHECK(retired==want.retired && retired>=1);
        CHECK(b.stop==want.stop && c==want.c && last==want.last);
        CHECK(!memcmp(got.r,want.r,sizeof(want.r)) && got.cpsr==want.cpsr);
        CHECK(d2.count<=1u && reused+d2.count==d1.count);
        if(d2.count)CHECK(d2.reads[0]==d1.reads[0]);
        ++from_cases;
    }
    CHECK(from_cases>100000 && from_refused>1000);
    /* The scheduler rule itself, both directions. */
    DevPollBounds b;b.other_done=0;
    b.arm7=0;b.other_cycles=10;CHECK(dev_native_poll_runs(&b,19) && dev_native_poll_runs(&b,20) && !dev_native_poll_runs(&b,21) && !dev_native_poll_runs(&b,22));
    b.arm7=1;b.other_cycles=20;CHECK(dev_native_poll_runs(&b,9) && !dev_native_poll_runs(&b,10));
    b.other_cycles=21;CHECK(dev_native_poll_runs(&b,10) && !dev_native_poll_runs(&b,11));
    b.other_done=1;CHECK(dev_native_poll_runs(&b,1000000));
    for(unsigned s=1;s<5;++s)CHECK(stops[s]>0);
    /* The G3X_GetClipMtx retry loop against its own hand-written model. */
    unsigned long long clip_cases=0,clip_stops[5]={0};
    for(unsigned n=0;n<200000;++n){
        DevClipCosts k;for(unsigned i=0;i<DEV_NATIVE_CLIP_OPS;++i)k.op[i]=1+next()%4u;
        const uint64_t c0=2000+next()%5000u,tick0=c0/2u;
        const unsigned other_done=(next()%10u)==0;
        const uint64_t other=tick0+(next()%600u);
        const uint64_t device_tick=(next()&1u)?tick0+next()%600u:UINT64_MAX;
        Device d1,d2;memset(&d1,0,sizeof(d1));
        d1.base=next();d1.ready_at=tick0+next()%800u;d1.stop_at=(next()%8u)?UINT64_MAX:tick0+next()%500u;d2=d1;
        State want;for(unsigned i=0;i<16;++i)want.r[i]=next();
        want.r[13]=stack_base+128u+4u*(next()%16u);want.r[15]=0x020B2EC8u;want.cpsr=(next()&0xf0000000u)|0x1fu;want.c=c0;
        for(unsigned i=0;i<64;++i)stack_mem[0][i]=stack_mem[1][i]=next();
        State got=want;
        clip_reference(&k,&want,&d1,other,other_done,device_tick);
        DevPollBounds cb;cb.other_cycles=other;cb.other_done=other_done;cb.arm7=0;cb.device_tick=device_tick;
        uint64_t c=got.c,last=0;mem_side=1;
        const unsigned retired=dev_native_clip_step(&k,got.r,&got.cpsr,&c,&last,&cb,step_read,clip_load,clip_store,&d2);
        CHECK(retired==want.retired && retired>=1 && cb.stop==want.stop && c==want.c && last==want.last);
        CHECK(!memcmp(got.r,want.r,sizeof(want.r)) && got.cpsr==want.cpsr);
        CHECK(!memcmp(stack_mem[0],stack_mem[1],sizeof(stack_mem[0])));
        CHECK(d1.count==d2.count && !memcmp(d1.reads,d2.reads,sizeof(uint64_t)*(d1.count<4096?d1.count:4096)));
        ++clip_cases;++clip_stops[cb.stop];
    }
    for(unsigned s=1;s<5;++s)CHECK(clip_stops[s]>0);
    printf("dev_native_poll checks=%llu cases=%llu reg_mask_cases=%llu stops=other:%llu,device:%llu,ready:%llu,read:%llu clip_cases=%llu clip_stops=%llu,%llu,%llu,%llu\n",
           checks,cases,reg_cases,stops[1],stops[2],stops[3],stops[4],clip_cases,clip_stops[1],clip_stops[2],clip_stops[3],clip_stops[4]);
    printf("dev_native_poll held_cases=%llu held_reads_skipped=%llu held_stops=device:%llu,ready:%llu mid_pass_cases=%llu refused=%llu\n",
           held_cases,held_skipped,held_stops[2],held_stops[3],from_cases,from_refused);
    return 0;
}
