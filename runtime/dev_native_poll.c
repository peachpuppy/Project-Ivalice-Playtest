/* Exact native stepping of a device poll loop; see dev_native_poll.h. */
#include "dev_native_poll.h"
int dev_native_poll_runs(const DevPollBounds* b,uint64_t c){
    if(b->other_done)return 1;
    if(!b->arm7){const uint64_t tick=c/2u;return tick<b->other_cycles || (tick==b->other_cycles && !(c&1u));}
    /* ARM7 at c ticks against ARM9 at other_cycles (2 x ticks). */
    const uint64_t arm9=b->other_cycles/2u;
    return arm9>c || (arm9==c && (b->other_cycles&1u));
}
static uint64_t tick_of(const DevPollBounds* b,uint64_t c){return b->arm7?c:c/2u;}
/* First clock (CPU units) at which tick_of(c) reaches device_tick. */
static uint64_t bound_cycles(const DevPollBounds* b){
    if(b->arm7)return b->device_tick;
    return b->device_tick>UINT64_MAX/2u?UINT64_MAX:b->device_tick*2u;
}
static unsigned poll_step(const DevPollLoop* loop,const DevPollCosts* costs,uint32_t r[16],uint32_t* cpsr,
                          uint64_t* cycles,uint64_t* last_start,DevPollBounds* bounds,DevPollRead read,void* context,
                          unsigned held,unsigned start,unsigned long long* reused){
    unsigned index=start,retired=0,have=0;uint64_t c=*cycles;uint32_t flags=*cpsr,kept=0;
    /* The mask register is never the loaded register (the caller checks the code). */
    const uint32_t mask=dev_native_poll_mask(loop,r);
    const uint64_t pass=(uint64_t)costs->load+costs->test+costs->branch,limit=bound_cycles(bounds);
    *last_start=c;bounds->stop=0;
    for(;;){
        if(retired){
            if(!dev_native_poll_runs(bounds,c)){bounds->stop=1;break;}
            if(tick_of(bounds,c)>=bounds->device_tick){bounds->stop=2;break;}
            *last_start=c;
        }
        if(index==0){
            unsigned stop_after=0;uint32_t value;
            if(have){
                /* Held value (busy, see below). Every whole pass that would start, test
                 * and branch before the bound repeats this one exactly: skip them. The
                 * pass now starting passed its checks above, so c < limit; the loop
                 * then runs the last pass instruction by instruction. */
                if(bounds->other_done && pass && limit>c){
                    const uint64_t skip=(limit-1u-c)/pass;
                    if(skip && skip<=(uint64_t)(0x40000000u-retired)/3u){c+=skip*pass;retired+=3u*(unsigned)skip;*reused+=skip;*last_start=c;}
                }
                value=kept;++*reused;
            }else{
                value=read(context,c,&stop_after);
                /* Held only for a busy read with no stop request: a held value never ends the loop. */
                if(held && (value&mask) && !stop_after){kept=value;have=1;}
            }
            r[loop->value_reg]=value;c+=costs->load;++retired;index=1;
            if(!(value&mask)){bounds->stop=3;break;}
            if(stop_after){bounds->stop=4;break;}
        }else if(index==1){
            const uint32_t result=r[loop->value_reg]&mask;
            /* TST: N and Z from the result, C from the immediate's shifter carry, V kept. */
            flags=(flags&0x3fffffffu)|(result&0x80000000u)|(result?0u:0x40000000u);
            if(loop->carry==0)flags&=~0x20000000u;else if(loop->carry==1)flags|=0x20000000u;
            c+=costs->test;++retired;index=2;
        }else{
            /* bne: taken, since the value just tested was busy. */
            c+=costs->branch;++retired;index=0;
        }
    }
    r[15]=loop->head+4u*index;
    *cpsr=flags;*cycles=c;return retired;
}
unsigned dev_native_poll_step(const DevPollLoop* loop,const DevPollCosts* costs,uint32_t r[16],uint32_t* cpsr,
                              uint64_t* cycles,uint64_t* last_start,DevPollBounds* bounds,DevPollRead read,void* context){
    unsigned long long unused=0;
    return poll_step(loop,costs,r,cpsr,cycles,last_start,bounds,read,context,0u,0u,&unused);
}
unsigned dev_native_poll_step_held(const DevPollLoop* loop,const DevPollCosts* costs,uint32_t r[16],uint32_t* cpsr,
                                   uint64_t* cycles,uint64_t* last_start,DevPollBounds* bounds,DevPollRead read,void* context,
                                   unsigned long long* reused){
    return poll_step(loop,costs,r,cpsr,cycles,last_start,bounds,read,context,1u,0u,reused);
}
unsigned dev_native_poll_step_from(const DevPollLoop* loop,const DevPollCosts* costs,unsigned start,uint32_t r[16],uint32_t* cpsr,
                                   uint64_t* cycles,uint64_t* last_start,DevPollBounds* bounds,DevPollRead read,void* context,
                                   unsigned long long* reused){
    /* Entered at the tst: it must find the value in rV busy. At the bne: Z clear (taken). */
    if(start==1 && !(r[loop->value_reg]&dev_native_poll_mask(loop,r)))return 0;
    if(start==2 && (*cpsr&0x40000000u))return 0;
    if(start<1 || start>2 || r[15]!=loop->head+4u*start)return 0;
    return poll_step(loop,costs,r,cpsr,cycles,last_start,bounds,read,context,1u,start,reused);
}
const uint32_t dev_native_clip_pc[DEV_NATIVE_CLIP_OPS]={
    0x020B2EC8u,0x020B2ECCu,0x02004F78u,0x02004F7Cu,0x02004F80u,0x02004F84u,
    0x02004F88u,0x02004F8Cu,0x02004F90u,0x020B2ED0u,0x020B2ED4u};
unsigned dev_native_clip_step(const DevClipCosts* costs,uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t* last_start,
                              DevPollBounds* bounds,DevPollRead read,DevPollLoad load,DevPollStore store,void* context){
    unsigned index=0,retired=0;uint64_t c=*cycles;uint32_t flags=*cpsr;
    *last_start=c;bounds->stop=0;
    for(;;){
        if(retired){
            if(!dev_native_poll_runs(bounds,c)){bounds->stop=1;break;}
            if(tick_of(bounds,c)>=bounds->device_tick){bounds->stop=2;break;}
            *last_start=c;
        }
        const unsigned op=index;
        switch(op){
        case 0:r[0]=r[4];index=1;break;
        case 1:r[14]=0x020B2ED0u;index=2;break;
        case 2:store(context,r[13]-8u,r[3]);store(context,r[13]-4u,r[14]);r[13]-=8u;index=3;break;
        case 3:r[2]=0x04000600u;index=4;break;
        case 4:r[1]=r[0];index=5;break;
        case 5:{unsigned stop_after=0;r[0]=read(context,c,&stop_after);index=6;
            c+=costs->op[op];++retired;
            if(!(r[0]&0x08000000u)){bounds->stop=3;goto out;}
            if(stop_after){bounds->stop=4;goto out;}
            continue;}
        case 6:flags&=0x1fffffffu;index=7;break; /* tst, busy: N=0 Z=0, C=0 (rotated immediate), V kept */
        case 7:r[0]=0xFFFFFFFFu;index=8;break;
        case 8:{r[3]=load(context,r[13]);const uint32_t target=load(context,r[13]+4u);r[13]+=8u;
            c+=costs->op[op];++retired;
            if(target!=0x020B2ED0u){       /* not this caller: hand the return to the guest */
                r[15]=target&~1u;if(target&1u)flags|=0x20u;bounds->stop=4;*cpsr=flags;*cycles=c;return retired;}
            index=9;continue;}
        case 9:flags=(flags&0x0fffffffu)|0x80000000u|0x20000000u;index=10;break; /* cmp 0xFFFFFFFF,#0: N=1 Z=0 C=1 V=0 */
        default:index=0;break;              /* bne taken */
        }
        c+=costs->op[op];++retired;
    }
out:
    r[15]=dev_native_clip_pc[index];
    *cpsr=flags;*cycles=c;return retired;
}
