/* Native-mode cartridge page drain; see dev_native_card.h. Original code. */
#include "dev_native_card.h"
const uint32_t dev_native_card_loop_words[DEV_NATIVE_CARD_WORDS]={
    0xE5923000u, /* ldr   r3,[r2] */
    0xE3130502u, /* tst   r3,#0x00800000 */
    0x0A000004u, /* beq   S (+4 words) */
    0xE5910000u, /* ldr   r0,[r1] */
    0xE35E0C02u, /* cmp   r14,#0x200 */
    0x3785010Cu, /* strcc r0,[r5,r12,lsl #2] */
    0x328EE004u, /* addcc r14,r14,#4 */
    0x328CC001u, /* addcc r12,r12,#1 */
    0xE3130102u, /* S: tst r3,#0x80000000 */
    0x1AFFFFF5u, /* bne   L (-11 words) */
};
uint32_t dev_native_card_word(const DevCard* card,unsigned i){
    const uint8_t* b=card->response+4u*i;
    return (uint32_t)b[0]|(uint32_t)b[1]<<8|(uint32_t)b[2]<<16|(uint32_t)b[3]<<24;
}
DevNativeCardCheck dev_native_card_plan(const DevCard* card,const uint32_t r[16],uint64_t now,DevNativeCardPlan* plan){
    if(r[2]!=0x040001A4u || r[1]!=0x04100010u || r[12]>128u || r[14]!=4u*r[12])return DEV_NATIVE_CARD_REGISTERS;
    /* A busy ARM9 B7 page read whose read position is the loop's word index.
     * Busy with position<length means at least one word remains. */
    if(card->owner!=0 || card->transfer_cpu!=0 || !card->busy || card->command[0]!=0xB7 ||
       card->length!=0x200u || card->position!=4u*r[12] || card->position>=card->length)return DEV_NATIVE_CARD_STATE;
    if(card->serial_busy)return DEV_NATIVE_CARD_SERIAL;
    const unsigned first=r[12],words=128u-first;
    /* The guest reads a ready word at once and each following word one bus
     * word time (4 clocks of 5 or 8 system ticks) after the previous read; the
     * first gap was already charged when the transfer started. */
    const uint64_t clock=(card->control&0x08000000u)?8u:5u;
    const uint64_t base=card->ready?now:(card->deadline>now?card->deadline:now);
    plan->first=first;plan->words=words;
    plan->destination=r[5]+4u*first;
    plan->last_word=dev_native_card_word(card,127u);
    plan->idle_status=card->control&0x7F7FFFFFu;
    plan->end_ticks=base+(uint64_t)(words-1u)*4u*clock;
    return DEV_NATIVE_CARD_OK;
}
uint64_t dev_native_card_exit_cycles(const DevCard* card,uint64_t cycles){
    const uint64_t clock=(card->control&0x08000000u)?8u:5u;
    unsigned busy=card->busy!=0,ready=card->ready!=0,position=card->position;
    uint64_t deadline=card->deadline;
    for(;;){
        /* 0: ldr r3,[r2] after the turn's card advance */
        if(busy && !ready && cycles/2>=deadline)ready=1;
        const unsigned seen_busy=busy,seen_ready=ready;++cycles;
        /* 1: tst  2: beq */
        if(busy && !ready && cycles/2>=deadline)ready=1;
        ++cycles;
        if(busy && !ready && cycles/2>=deadline)ready=1;
        ++cycles;
        if(seen_ready){
            /* 3: ldr r0,[r1] consumes the ready word at this instruction's tick */
            if(busy && !ready && cycles/2>=deadline)ready=1;
            const uint64_t read_tick=cycles/2;++cycles;
            position+=4u;ready=0;
            if(position>=card->length)busy=0;
            else deadline=read_tick+4u*clock;
            /* 4: cmp  5: strcc  6: addcc  7: addcc */
            for(unsigned i=0;i<4;++i){if(busy && !ready && cycles/2>=deadline)ready=1;++cycles;}
        }
        /* 8: tst busy  9: bne (on the status read at 0) */
        for(unsigned i=0;i<2;++i){if(busy && !ready && cycles/2>=deadline)ready=1;++cycles;}
        if(!seen_busy)return cycles;
    }
}
static uint32_t nzcv(uint32_t cpsr,unsigned n,unsigned z,int c,int v){
    cpsr=(cpsr&~0xC0000000u)|(n?0x80000000u:0u)|(z?0x40000000u:0u);
    if(c>=0)cpsr=(cpsr&~0x20000000u)|(c?0x20000000u:0u);
    if(v>=0)cpsr=(cpsr&~0x10000000u)|(v?0x10000000u:0u);
    return cpsr;
}
unsigned dev_native_card_step(DevCard* card,uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t* last_start,
                              DevNativeCardBounds* bounds,DevNativeCardStore store,void* context){
    const uint64_t clock=(card->control&0x08000000u)?8u:5u;
    unsigned index=0,retired=0;uint64_t c=*cycles;uint32_t flags=*cpsr;
    *last_start=c;bounds->stop=4;
    for(;;){
        if(retired){
            /* Would reference mode spend the next turn on anything else? */
            const uint64_t tick=c/2;
            if(!bounds->other_done && !(tick<bounds->other_cycles || (tick==bounds->other_cycles && !(c&1u)))){bounds->stop=1;break;}
            if(tick>=bounds->device_tick){bounds->stop=2;break;}
            /* That turn's card advance (dev_card_advance with no serial byte);
             * repeating it in the ordinary turn after a stop changes nothing. */
            if(tick>=card->time){
                card->time=tick;
                if(card->busy && !card->ready && tick>=card->deadline){if(card->length)card->ready=1;else break;}
            }
            if(index==3 && card->ready && card->position+4u>=card->length){bounds->stop=3;break;}
            *last_start=c;
        }
        switch(index){
        case 0:r[3]=(card->control&0x7F7FFFFFu)|(card->busy?0x80000000u:0u)|(card->ready?0x00800000u:0u);index=1;break;
        case 1:flags=nzcv(flags,0,!(r[3]&0x00800000u),0,-1);index=2;break;
        case 2:index=(flags&0x40000000u)?8u:3u;break;
        case 3:
            if(card->ready){
                const unsigned p=card->position;
                card->latch=dev_native_card_word(card,p/4u);card->position=p+4u;card->ready=0;
                ++card->words;if(card->command[0]==0xB7)++card->rom_words;
                card->deadline=card->time+clock*(4u+((card->position&511u)?0u:(card->control>>16)&63u));
            }
            r[0]=card->latch;index=4;break;
        case 4:{const uint32_t a=r[14],res=a-0x200u;
            flags=nzcv(flags,res>>31,res==0,a>=0x200u,((a^0x200u)&(a^res)&0x80000000u)!=0);index=5;break;}
        case 5:if(!(flags&0x20000000u))store(context,r[5]+(r[12]<<2),r[0]);index=6;break;
        case 6:if(!(flags&0x20000000u))r[14]+=4u;index=7;break;
        case 7:if(!(flags&0x20000000u))r[12]+=1u;index=8;break;
        case 8:flags=nzcv(flags,(r[3]&0x80000000u)!=0,!(r[3]&0x80000000u),1,-1);index=9;break;
        default:index=(flags&0x40000000u)?10u:0u;break;
        }
        ++c;++retired;
        if(index==10)break;
    }
    r[15]=index==10?DEV_NATIVE_CARD_EXIT:DEV_NATIVE_CARD_LOOP+4u*index;
    *cpsr=flags;*cycles=c;return retired;
}
void dev_native_card_apply(DevCard* card,uint32_t r[16],uint32_t* cpsr,const DevNativeCardPlan* plan){
    /* Card: every remaining data read, then dev_card.c finish(). */
    card->latch=plan->last_word;card->position=card->length;
    card->words+=plan->words;card->rom_words+=plan->words;
    card->busy=0;card->ready=0;
    if(card->auxiliary&0x4000u)card->irq[card->transfer_cpu]|=1u<<19;
    /* Registers: last data word, final status read, counters at page end. */
    r[0]=plan->last_word;r[3]=plan->idle_status;r[12]=128u;r[14]=0x200u;r[15]=DEV_NATIVE_CARD_EXIT;
    /* Flags of the last executed instructions: "cmp r14,#0x200" ran for at
     * least one word (V=0, no signed overflow for 0..0x1FC), then the final
     * "tst r3,#0x80000000": N=0 and Z=1 (busy clear), C=1 from the rotated
     * immediate's top bit. Q and the low CPSR bits are unchanged. */
    *cpsr=(*cpsr&0x0FFFFFFFu)|0x60000000u;
}
