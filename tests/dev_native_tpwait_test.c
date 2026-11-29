/* Authored check for runtime/dev_native_tpwait.c. No game data: a modelled
 * busy-flag word, a modelled IRQ controller (IME, IE, IF) with scheduled
 * interrupt sources, and a hand-written C model of the documented five
 * instruction wait loop. The reference spins one instruction per cycle and
 * takes an IRQ at any instruction boundary; native mode halts at the loop head
 * in 64-system-tick (128-cycle) idle slices, as the runtime's halt does, then
 * takes the IRQ and re-checks. Both must leave the same registers and flags,
 * take the same IRQs, and native may finish at most one idle slice per wake
 * later. */
#include "dev_native_tpwait.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned long long checks;
#define CHECK(x) do{++checks;if(!(x)){fprintf(stderr,"native tpwait check failed line %d\n",__LINE__);exit(1);}}while(0)
#define VBLANK 1u
#define FIFO DEV_NATIVE_TPWAIT_IPC_RECEIVE_IRQ
#define SLICE 128u   /* ARM9 cycles per halt idle slice (64 system ticks) */
#define HANDLER 40u  /* modelled IRQ handler cost */
typedef struct Event {uint64_t at;uint32_t irq;uint32_t clears;} Event;
typedef struct Machine {
    uint32_t r[16],cpsr,ime,ie,iflags,busy,clear_pending;
    uint64_t cycles,steps;unsigned pc,irqs,halts;
    Event ev[8];unsigned events,next;
} Machine;
static void poll(Machine* m){
    while(m->next<m->events && m->ev[m->next].at<=m->cycles){
        m->iflags|=m->ev[m->next].irq;if(m->ev[m->next].irq&FIFO)m->clear_pending|=m->ev[m->next].clears;++m->next;}
}
/* The IRQ handler saves and restores every register and the flags; the FIFO
 * source runs the touch reply callback, which clears the replied bits. */
static void deliver(Machine* m){
    poll(m);
    if((m->cpsr&0x80u) || !m->ime || !(m->ie&m->iflags))return;
    ++m->irqs;m->cycles+=HANDLER;
    if(m->ie&m->iflags&FIFO){m->busy&=~m->clear_pending;m->clear_pending=0;}
    m->iflags&=~(m->ie&m->iflags);
}
static void exec(Machine* m){
    uint32_t* r=m->r;
    switch(m->pc){
    case 0:r[1]=DEV_NATIVE_TPWAIT_STATE;m->pc=1;break;
    case 1:r[2]=m->busy&0xFFFFu;m->pc=2;break;
    case 2:{uint32_t res=r[2]&r[0];m->cpsr=(m->cpsr&0x3FFFFFFFu)|(res&0x80000000u)|(res?0u:0x40000000u);m->pc=3;break;}
    case 3:m->pc=(m->cpsr&0x40000000u)?4:1;break;
    case 4:r[15]=r[14]&((r[14]&1u)?~1u:~3u);m->cpsr=(m->cpsr&~0x20u)|((r[14]&1u)<<5);m->pc=5;break;
    default:CHECK(0);
    }
    if(m->pc<5)r[15]=DEV_NATIVE_TPWAIT_ENTRY+4u*m->pc;
    ++m->cycles;++m->steps;CHECK(m->cycles<50000000ull);
}
static void reference(Machine* m){while(m->pc!=5){deliver(m);exec(m);}}
static void native(Machine* m){
    while(m->pc!=5){
        deliver(m);
        if(m->pc==1){
            DevNativeTpWaitDecision d=dev_native_tpwait_decide(m->r,m->cpsr,m->busy,m->ime,m->ie);
            if(d==DEV_NATIVE_TPWAIT_HALT){
                ++m->halts;
                /* ARM9 halt wakes on IE&IF with IME set; devices keep running. */
                for(;;){poll(m);if(m->ime && (m->ie&m->iflags))break;m->cycles+=SLICE;CHECK(m->cycles<50000000ull);}
                continue;
            }
            CHECK(d==DEV_NATIVE_TPWAIT_CLEAR);  /* every modelled case can deliver the IRQ */
        }
        exec(m);
    }
}
static void setup(Machine* m,uint32_t mask,uint32_t busy,uint32_t cpsr,const Event* ev,unsigned events){
    memset(m,0,sizeof(*m));
    for(unsigned i=0;i<16;++i)m->r[i]=0x3C3C0000u+0x101u*i;
    m->r[0]=mask;m->r[13]=0x027E3F00u;m->r[14]=0x0200DCA0u;m->r[15]=DEV_NATIVE_TPWAIT_ENTRY;
    m->cpsr=cpsr;m->ime=1;m->ie=VBLANK|FIFO;m->busy=busy;
    memcpy(m->ev,ev,events*sizeof(*ev));m->events=events;
}
static void compare(uint32_t mask,uint32_t busy,uint32_t cpsr,const Event* ev,unsigned events,unsigned want_irqs){
    Machine a,b;setup(&a,mask,busy,cpsr,ev,events);setup(&b,mask,busy,cpsr,ev,events);
    reference(&a);native(&b);
    CHECK(!memcmp(a.r,b.r,sizeof(a.r)));
    CHECK(a.cpsr==b.cpsr);
    CHECK((a.cpsr&0x30000000u)==(cpsr&0x30000000u));      /* C and V unchanged by tst */
    CHECK(a.irqs==want_irqs && b.irqs==want_irqs);
    CHECK(dev_native_tpwait_exit_ok(mask,0x027E3F00u,a.r,a.cpsr) && dev_native_tpwait_exit_ok(mask,0x027E3F00u,b.r,b.cpsr));
    /* Native is never earlier than one wait-loop pass before the reference, and
     * later by at most one idle slice (plus the loop's own pass) per wake. */
    CHECK(b.cycles+4u>=a.cycles);
    CHECK(b.cycles<=a.cycles+(uint64_t)(SLICE+4u)*(b.halts?b.halts:1u));
    /* A wait that outlasts the first loop pass halts at least once per IRQ it
     * needs; one that is already clear runs exactly as the reference. */
    if((busy&mask) && a.cycles>HANDLER*want_irqs+16u){CHECK(b.halts>=1 && b.halts<=want_irqs && b.steps<=a.steps);}
    if(!(busy&mask)){CHECK(b.halts==0 && b.cycles==a.cycles && b.steps==5 && a.steps==5);}
}
int main(void){
    const uint32_t cpsrs[]={0x0000001Fu,0x3000001Fu,0x9000001Fu,0x2000003Fu&~0x20u};
    /* One request, one reply at many times relative to the slice grid. */
    const uint64_t times[]={0,1,2,3,4,5,50,127,128,129,255,256,1000,4999,20000};
    for(unsigned c=0;c<sizeof(cpsrs)/sizeof(cpsrs[0]);++c)
        for(unsigned t=0;t<sizeof(times)/sizeof(times[0]);++t){
            Event e[1]={{times[t],FIFO,1u}};compare(1u,1u,cpsrs[c],e,1,1);
        }
    /* Every reply time over a range: the alignment of IRQ to the loop does not matter. */
    for(uint64_t t=0;t<3000;t+=7){Event e[1]={{t,FIFO,1u}};compare(1u,1u,0x1Fu,e,1,1);}
    /* A VBlank that does not clear the bit, then the reply: two IRQs, two halts. */
    {Event e[2]={{500,VBLANK,0},{3000,FIFO,1u}};compare(1u,1u,0x1Fu,e,2,2);}
    /* A reply for another request (bit 4) first, then ours. */
    {Event e[2]={{700,FIFO,0x10u},{2600,FIFO,1u}};compare(1u,0x11u,0x1Fu,e,2,2);}
    /* Two requested bits answered by two replies. */
    {Event e[2]={{1000,FIFO,1u},{2500,FIFO,2u}};compare(3u,3u,0x1Fu,e,2,2);}
    /* Nothing to wait for: the decision is CLEAR and the run is identical. */
    {Event e[1]={{100,FIFO,1u}};compare(1u,0u,0x1Fu,e,1,0);compare(1u,2u,0x1Fu,e,1,0);}
    /* Decisions that keep the guest spinning. */
    uint32_t r[16]={0};r[0]=1;r[1]=DEV_NATIVE_TPWAIT_STATE;
    CHECK(dev_native_tpwait_decide(r,0x1Fu,1,1,FIFO)==DEV_NATIVE_TPWAIT_HALT);
    CHECK(dev_native_tpwait_decide(r,0x1Fu,1,1,FIFO|VBLANK)==DEV_NATIVE_TPWAIT_HALT);
    CHECK(dev_native_tpwait_decide(r,0x9Fu,1,1,FIFO)==DEV_NATIVE_TPWAIT_IRQ_MASKED);
    CHECK(dev_native_tpwait_decide(r,0x1Fu,1,0,FIFO)==DEV_NATIVE_TPWAIT_IME_OFF);
    CHECK(dev_native_tpwait_decide(r,0x1Fu,1,1,VBLANK)==DEV_NATIVE_TPWAIT_NO_FIFO_IRQ);
    CHECK(dev_native_tpwait_decide(r,0x9Fu,0,0,0)==DEV_NATIVE_TPWAIT_CLEAR);         /* clear wins over masks */
    CHECK(dev_native_tpwait_decide(r,0x1Fu,0x10000u,1,FIFO)==DEV_NATIVE_TPWAIT_CLEAR); /* only 16 bits are loaded */
    r[0]=0;CHECK(dev_native_tpwait_decide(r,0x1Fu,0xFFFFu,1,FIFO)==DEV_NATIVE_TPWAIT_CLEAR);
    r[0]=1;r[1]=DEV_NATIVE_TPWAIT_STATE+4u;CHECK(dev_native_tpwait_decide(r,0x1Fu,1,1,FIFO)==DEV_NATIVE_TPWAIT_REGISTERS);
    /* The exit check rejects each wrong field. */
    uint32_t x[16]={0};x[0]=1;x[1]=DEV_NATIVE_TPWAIT_STATE;x[2]=2;x[13]=0x027E3F00u;
    CHECK(dev_native_tpwait_exit_ok(1,0x027E3F00u,x,0x4000001Fu));
    CHECK(dev_native_tpwait_exit_ok(1,0x027E3F00u,x,0x7000001Fu));                    /* C,V free */
    CHECK(!dev_native_tpwait_exit_ok(1,0x027E3F00u,x,0x0000001Fu));                   /* Z clear */
    CHECK(!dev_native_tpwait_exit_ok(1,0x027E3F00u,x,0xC000001Fu));                   /* N set */
    CHECK(!dev_native_tpwait_exit_ok(2,0x027E3F00u,x,0x4000001Fu));                   /* r0 changed */
    CHECK(!dev_native_tpwait_exit_ok(1,0x027E3F04u,x,0x4000001Fu));                   /* r13 changed */
    x[2]=3;CHECK(!dev_native_tpwait_exit_ok(1,0x027E3F00u,x,0x4000001Fu));            /* bit still set */
    x[2]=0x10000u;CHECK(!dev_native_tpwait_exit_ok(1,0x027E3F00u,x,0x4000001Fu));     /* not a u16 */
    x[2]=2;x[1]=0;CHECK(!dev_native_tpwait_exit_ok(1,0x027E3F00u,x,0x4000001Fu));     /* r1 changed */
    /* The encodings: ldr r1,[pc,#0xc] reaches the literal word. */
    CHECK((dev_native_tpwait_words[0]&0xFFFu)==DEV_NATIVE_TPWAIT_ENTRY+8u+0xCu-DEV_NATIVE_TPWAIT_ENTRY-8u);
    CHECK(DEV_NATIVE_TPWAIT_ENTRY+8u+(dev_native_tpwait_words[0]&0xFFFu)==DEV_NATIVE_TPWAIT_ENTRY+4u*5u);
    CHECK(DEV_NATIVE_TPWAIT_LOOP==DEV_NATIVE_TPWAIT_ENTRY+4u && DEV_NATIVE_TPWAIT_EXIT==DEV_NATIVE_TPWAIT_ENTRY+16u);
    CHECK(dev_native_tpwait_words[5]==DEV_NATIVE_TPWAIT_STATE);
    printf("dev_native_tpwait checks=%llu\n",checks);
    return 0;
}
