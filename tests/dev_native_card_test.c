/* Authored check for runtime/dev_native_card.c. No game data: a synthetic
 * card image and a hand-written C model of the documented ten-instruction
 * page loop, stepped one instruction (one ARM9 cycle) at a time with the card
 * advanced before every instruction, as the reference scheduler does. The
 * native drain, started at the same point, must leave the same memory,
 * R0-R15, CPSR flags, card fields and card IRQ. */
#include "dev_native_card.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native card check failed line %d\n",__LINE__);exit(1);}}while(0)
static uint8_t rom[0x40000];
static int source(void* context,uint64_t a,uint8_t* b,size_t n){(void)context;if(a+n>sizeof(rom))return 0;memcpy(b,rom+(size_t)a,n);return 1;}
#define DEST 0x02200000u
typedef struct Machine {
    DevCard card;uint32_t r[16];uint32_t cpsr;uint64_t cycles;unsigned pc;  /* pc: instruction index 0..9, 10=exit */
    uint8_t mem[0x200];
} Machine;
static uint32_t readreg(DevCard* s,uint32_t a){uint32_t v=0;CHECK(dev_card_read(s,0,a,4,&v)==DEV_CARD_OK);return v;}
static void flags_nz(Machine* m,uint32_t res){m->cpsr=(m->cpsr&~0xC0000000u)|(res&0x80000000u)|(res?0u:0x40000000u);}
static void set_c(Machine* m,unsigned c){m->cpsr=(m->cpsr&~0x20000000u)|(c?0x20000000u:0u);}
static void set_v(Machine* m,unsigned v){m->cpsr=(m->cpsr&~0x10000000u)|(v?0x10000000u:0u);}
static unsigned flag_z(const Machine* m){return (m->cpsr>>30)&1u;}
static unsigned flag_c(const Machine* m){return (m->cpsr>>29)&1u;}
/* One reference step: the scheduler advances the card, then one instruction
 * retires with one cycle. */
static void step(Machine* m){
    CHECK(dev_card_advance(&m->card,m->cycles/2)==DEV_CARD_OK);
    switch(m->pc){
    case 0:m->r[3]=readreg(&m->card,m->r[2]);m->pc=1;break;
    case 1:{uint32_t res=m->r[3]&0x00800000u;flags_nz(m,res);set_c(m,0);m->pc=2;break;}
    case 2:m->pc=flag_z(m)?8:3;break;
    case 3:m->r[0]=readreg(&m->card,m->r[1]);m->pc=4;break;
    case 4:{uint32_t a=m->r[14],b=0x200u,res=a-b;flags_nz(m,res);set_c(m,a>=b);set_v(m,((a^b)&(a^res)&0x80000000u)!=0);m->pc=5;break;}
    case 5:if(!flag_c(m)){uint32_t addr=m->r[5]+(m->r[12]<<2);CHECK(addr>=DEST && addr+4<=DEST+0x200);
               for(unsigned i=0;i<4;++i)m->mem[addr-DEST+i]=(uint8_t)(m->r[0]>>(8*i));}
           m->pc=6;break;
    case 6:if(!flag_c(m))m->r[14]+=4;m->pc=7;break;
    case 7:if(!flag_c(m))m->r[12]+=1;m->pc=8;break;
    case 8:{uint32_t res=m->r[3]&0x80000000u;flags_nz(m,res);set_c(m,1);m->pc=9;break;}
    case 9:m->pc=flag_z(m)?10:0;break;
    default:CHECK(0);
    }
    m->r[15]=m->pc==10?DEV_NATIVE_CARD_EXIT:DEV_NATIVE_CARD_LOOP+4u*m->pc;
    ++m->cycles;
}
static void start(Machine* m,uint32_t control,uint16_t aux,uint32_t rom_address,uint64_t cycles){
    memset(m,0,sizeof(*m));
    dev_card_reset(&m->card);DevCardSource src={source,0,sizeof(rom),sizeof(rom)};CHECK(dev_card_bind(&m->card,src)==DEV_CARD_OK);
    CHECK(dev_card_advance(&m->card,cycles/2)==DEV_CARD_OK);
    CHECK(dev_card_write(&m->card,0,0x040001a0,2,aux)==DEV_CARD_OK);
    uint8_t b[8]={0xb7,(uint8_t)(rom_address>>24),(uint8_t)(rom_address>>16),(uint8_t)(rom_address>>8),(uint8_t)rom_address,0,0,0};
    for(unsigned i=0;i<8;++i)CHECK(dev_card_write(&m->card,0,0x040001a8+i,1,b[i])==DEV_CARD_OK);
    CHECK(dev_card_write(&m->card,0,0x040001a4,4,control)==DEV_CARD_OK);
    for(unsigned i=0;i<16;++i)m->r[i]=0x11110000u*(i+1);
    m->r[1]=0x04100010u;m->r[2]=0x040001A4u;m->r[5]=DEST;m->r[12]=0;m->r[14]=0;m->r[15]=DEV_NATIVE_CARD_LOOP;
    m->cpsr=0x9000001Fu;m->cycles=cycles;m->pc=0;
    memset(m->mem,0xEE,sizeof(m->mem));
}
static uint64_t native(Machine* m){
    DevNativeCardPlan plan;
    CHECK(m->pc==0);
    CHECK(dev_card_advance(&m->card,m->cycles/2)==DEV_CARD_OK);
    CHECK(dev_native_card_plan(&m->card,m->r,m->cycles/2,&plan)==DEV_NATIVE_CARD_OK);
    const uint64_t exit_cycles=dev_native_card_exit_cycles(&m->card,m->cycles);
    CHECK(exit_cycles>m->cycles);
    CHECK(plan.first==m->r[12] && plan.words==128u-m->r[12] && plan.destination==DEST+4u*m->r[12]);
    CHECK(plan.end_ticks>=m->cycles/2);
    for(unsigned i=0;i<plan.words;++i){uint32_t w=dev_native_card_word(&m->card,plan.first+i);
        for(unsigned j=0;j<4;++j)m->mem[plan.destination-DEST+4u*i+j]=(uint8_t)(w>>(8*j));}
    dev_native_card_apply(&m->card,m->r,&m->cpsr,&plan);m->pc=10;
    return exit_cycles;
}
static void same(const Machine* a,const Machine* b){
    CHECK(!memcmp(a->mem,b->mem,sizeof(a->mem)));
    CHECK(!memcmp(a->r,b->r,sizeof(a->r)));
    CHECK(a->cpsr==b->cpsr);
    CHECK(a->card.busy==b->card.busy && a->card.ready==b->card.ready && a->card.position==b->card.position);
    CHECK(a->card.length==b->card.length && a->card.latch==b->card.latch && a->card.words==b->card.words);
    CHECK(a->card.rom_words==b->card.rom_words && a->card.transfers==b->card.transfers && a->card.control==b->card.control);
    CHECK(a->card.irq[0]==b->card.irq[0] && a->card.irq[1]==b->card.irq[1]);
    CHECK(!memcmp(a->card.command,b->card.command,sizeof(a->card.command)));
}
/* Run the reference loop to the first arrival at the loop head with r12==k,
 * fork, finish both ways. With wait_ready the guest arrives late instead: its
 * clock is moved to the next word's deadline, so that word is already ready
 * when both paths continue. */
static void compare(uint32_t control,uint16_t aux,uint32_t rom_address,unsigned k,int wait_ready){
    Machine ref,nat;start(&ref,control,aux,rom_address,1000);
    for(unsigned guard=0;guard<2000000;++guard){
        if(ref.pc==0 && ref.r[12]==k)break;
        step(&ref);CHECK(ref.pc!=10);
    }
    CHECK(ref.pc==0 && ref.r[12]==k);
    if(wait_ready && !ref.card.ready){
        if(2u*ref.card.deadline>ref.cycles)ref.cycles=2u*ref.card.deadline;
        CHECK(dev_card_advance(&ref.card,ref.cycles/2)==DEV_CARD_OK);CHECK(ref.card.ready);
    }
    nat=ref;
    while(ref.pc!=10)step(&ref);
    /* Timing A2: the predicted exit clock is the loop model's exact exit clock. */
    CHECK(native(&nat)==ref.cycles);
    same(&ref,&nat);
    /* Every word reached memory and the counters ended at the page end. */
    for(unsigned i=0;i<512;++i)CHECK(ref.mem[i]==rom[((rom_address&~4095u)|((rom_address+i)&4095u))&(sizeof(rom)-1)]);
    CHECK(ref.r[12]==128u && ref.r[14]==0x200u && ref.r[15]==DEV_NATIVE_CARD_EXIT);
}
/* Timing A3: at every arrival at the loop head, run the loop in C until the
 * other CPU (always `lead` ticks ahead of this one) would get the next turn,
 * or a device event at `event` ticks, or the final read; the reference model
 * runs whatever is left. Everything must equal the pure reference run,
 * including the cycle clock. */
static void store_word(void* context,uint32_t address,uint32_t value){
    Machine* m=(Machine*)context;CHECK(address>=DEST && address+4<=DEST+0x200);
    for(unsigned i=0;i<4;++i)m->mem[address-DEST+i]=(uint8_t)(value>>(8*i));
}
static void exact_compare(uint32_t control,uint16_t aux,uint32_t rom_address,uint64_t lead,uint64_t event){
    Machine ref,nat;start(&ref,control,aux,rom_address,1000);nat=ref;
    while(ref.pc!=10)step(&ref);
    unsigned calls=0;
    while(nat.pc!=10){
        if(nat.pc!=0){step(&nat);continue;}
        CHECK(dev_card_advance(&nat.card,nat.cycles/2)==DEV_CARD_OK); /* the turn's own advance */
        DevNativeCardBounds bounds;bounds.other_cycles=nat.cycles/2+lead;bounds.other_done=lead==0;
        bounds.device_tick=event?event:UINT64_MAX;
        uint64_t last=0;const uint64_t before=nat.cycles;
        const unsigned retired=dev_native_card_step(&nat.card,nat.r,&nat.cpsr,&nat.cycles,&last,&bounds,store_word,&nat);
        CHECK(retired>=1 && nat.cycles==before+retired && last>=before && last<nat.cycles);
        nat.pc=nat.r[15]==DEV_NATIVE_CARD_EXIT?10u:(nat.r[15]-DEV_NATIVE_CARD_LOOP)/4u;
        ++calls;
    }
    CHECK(calls>0);
    same(&ref,&nat);
    CHECK(ref.cycles==nat.cycles);
}
static void fallback(void){
    Machine m;DevNativeCardPlan plan;
    start(&m,0xA1416657u,0x8000,0x9000,1000);
    CHECK(dev_native_card_plan(&m.card,m.r,500,&plan)==DEV_NATIVE_CARD_OK);
    Machine x=m;x.r[2]=0x040001A0u;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_REGISTERS);
    x=m;x.r[1]=0x04100014u;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_REGISTERS);
    x=m;x.r[12]=129;x.r[14]=4*129;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_REGISTERS);
    x=m;x.r[14]=4;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_REGISTERS);
    x=m;x.r[12]=1;x.r[14]=4;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_STATE); /* position 0 != 4 */
    x=m;x.card.owner=1;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_STATE);
    x=m;x.card.transfer_cpu=1;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_STATE);
    x=m;x.card.busy=0;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_STATE);
    x=m;x.card.command[0]=0xB8;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_STATE);
    x=m;x.card.length=0x400;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_STATE);
    x=m;x.card.serial_busy=1;CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_SERIAL);
    /* A real 1 KiB transfer (length code 2) is refused, not drained. */
    start(&x,0xA2416657u,0x8000,0x9000,1000);CHECK(dev_native_card_plan(&x.card,x.r,500,&plan)==DEV_NATIVE_CARD_STATE);
    /* Not busy after the page completed through the reference loop. */
    start(&x,0xA1416657u,0x8000,0x9000,1000);while(x.pc!=10)step(&x);
    x.r[12]=0;x.r[14]=0;CHECK(dev_native_card_plan(&x.card,x.r,x.cycles/2,&plan)==DEV_NATIVE_CARD_STATE);
}
static void timing(void){
    /* The first word's deadline includes gap1; later words are 4 clocks apart. */
    Machine m;DevNativeCardPlan plan;start(&m,0xA1416657u,0x8000,0x9000,1000);
    CHECK(dev_native_card_plan(&m.card,m.r,500,&plan)==DEV_NATIVE_CARD_OK);
    CHECK(plan.end_ticks==m.card.deadline+127u*4u*5u);
    start(&m,0xA9416657u,0x8000,0x9000,1000); /* bit27: 8-tick clock */
    CHECK(dev_native_card_plan(&m.card,m.r,500,&plan)==DEV_NATIVE_CARD_OK);
    CHECK(plan.end_ticks==m.card.deadline+127u*4u*8u);
}
int main(void){
    for(unsigned i=0;i<sizeof(rom);++i)rom[i]=(uint8_t)((i*131u)^(i>>7)^(i>>13));
    const uint32_t controls[2]={0xA1416657u,0xA9416657u};
    for(unsigned c=0;c<2;++c)for(unsigned irq=0;irq<2;++irq){
        const uint16_t aux=(uint16_t)(0x8000u|(irq?0x4000u:0u));
        compare(controls[c],aux,0x9000,0,0);    /* first word not ready yet */
        compare(controls[c],aux,0x9000,0,1);    /* first word already ready */
        compare(controls[c],aux,0x9A00,5,0);    /* mid-page entry */
        compare(controls[c],aux,0x9A00,64,1);
        compare(controls[c],aux,0x1F000,127,0); /* last word only */
        compare(controls[c],aux,0x3FE00,127,1);
    }
    const uint64_t leads[5]={0,1,3,64,1000};
    for(unsigned c=0;c<2;++c)for(unsigned i=0;i<5;++i){
        exact_compare(controls[c],0x8000,0x9000,leads[i],0);
        exact_compare(controls[c],0xC000,0x9A00,leads[i],0);
    }
    exact_compare(0xA1416657u,0x8000,0x9000,0,5000);   /* a device event inside the transfer */
    fallback();
    timing();
    for(unsigned i=0;i<DEV_NATIVE_CARD_WORDS;++i)CHECK(dev_native_card_loop_words[i]!=0);
    printf("dev_native_card checks=%u\n",checks);
    return 0;
}
