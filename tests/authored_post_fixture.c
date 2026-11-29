/* Authored C protocol fixture: explicit operations, never instruction decoding. */
#include "runtime_arm.h"
#include "probe_config.h"
#define P(o) (INIT_ENTRY+(o))
static void step(uint32_t pc) { g_cpu.R[15]=pc;++g_insn_count[0];runtime_insn_slow();runtime_tick(1); }
static void cmp(uint32_t a,uint32_t b) { arm_set_nzcv_sub(a,b,a-b); }
static void branch(uint32_t pc) { g_cpu.R[15]=pc;NdsLinkSlot s={0,0,pc,0};runtime_link_branch(&s); }
static void call(uint32_t pc,uint32_t target) {
    g_cpu.R[14]=pc+4;g_cpu.R[15]=target;runtime_call_push_return(pc+4);
    NdsLinkSlot s={0,0,target,0};runtime_link_call(&s);
}
void authored_post_continue(void) {
    step(P(44));g_cpu.R[0]=bus_read_u32(P(0x800));step(P(48));g_cpu.R[1]=bus_read_u32(P(0x804));
    do {
        step(P(52));runtime_coproc_write(15,0,7,10,4,g_cpu.R[0]);
        step(P(56));runtime_coproc_write(15,0,7,5,1,g_cpu.R[0]);
        step(P(60));runtime_coproc_write(15,0,7,14,1,g_cpu.R[0]);
        step(P(64));g_cpu.R[0]+=32;step(P(68));cmp(g_cpu.R[0],g_cpu.R[1]);step(P(72));
    } while(!(g_cpu.cpsr&0x20000000u));
    step(P(76));g_cpu.R[0]=bus_read_u32(P(0x808));step(P(80));g_cpu.R[1]=bus_read_u32(P(0x80c));
    step(P(84));bus_write_u32(g_cpu.R[0],g_cpu.R[1]);step(P(88));g_cpu.R[0]=bus_read_u32(P(0x810));
    step(P(92));g_cpu.R[2]=bus_read_u32(g_cpu.R[0]);step(P(96));g_cpu.R[5]=bus_read_u16(g_cpu.R[0]+2);
    step(P(100));g_cpu.R[0]=bus_read_u32(P(0x814));step(P(104));call(P(104),P(0x500));
    step(P(108));g_cpu.R[14]=bus_read_u32(P(0x818));step(P(112));g_cpu.R[6]=bus_read_u32(P(0x81c));
    step(P(116));g_cpu.R[15]=g_cpu.R[6];runtime_call_should_return(g_cpu.R[15]);runtime_dispatch_with_exchange(g_cpu.R[15]);
}
void authored_post_walker(void) {
    step(P(0x500));g_cpu.R[13]-=16;
    bus_write_u32(g_cpu.R[13],g_cpu.R[4]);bus_write_u32(g_cpu.R[13]+4,g_cpu.R[5]);
    bus_write_u32(g_cpu.R[13]+8,g_cpu.R[6]);bus_write_u32(g_cpu.R[13]+12,g_cpu.R[14]);
    step(P(0x504));g_cpu.R[4]=g_cpu.R[0];
    for(;;) {
        step(P(0x508));g_cpu.R[6]=bus_read_u32(g_cpu.R[4]);g_cpu.R[4]+=4;
        step(P(0x50c));cmp(g_cpu.R[6],0);step(P(0x510));if(g_cpu.cpsr&0x40000000u)break;
        step(P(0x514));call(P(0x514),g_cpu.R[6]);step(P(0x518));
    }
    step(P(0x51c));g_cpu.R[4]=bus_read_u32(g_cpu.R[13]);g_cpu.R[5]=bus_read_u32(g_cpu.R[13]+4);
    g_cpu.R[6]=bus_read_u32(g_cpu.R[13]+8);g_cpu.R[15]=bus_read_u32(g_cpu.R[13]+12);g_cpu.R[13]+=16;
    runtime_call_should_return(g_cpu.R[15]);
}
void authored_post_callback_one(void) {
    step(P(0x580));g_cpu.R[2]=0x90;step(P(0x584));g_cpu.R[1]=bus_read_u32(P(0x820));
    step(P(0x588));g_cpu.R[0]=0;step(P(0x58c));bus_write_u32(g_cpu.R[1]+(g_cpu.R[0]<<2),g_cpu.R[2]);
    step(P(0x590));bus_write_u16(g_cpu.R[1]+2,(uint16_t)g_cpu.R[5]);
    step(P(0x594));g_cpu.R[15]=g_cpu.R[14];runtime_call_should_return(g_cpu.R[15]);
}
void authored_post_callback_two(void) {
    step(P(0x5a0));g_cpu.R[3]=g_cpu.R[2]+0x90;step(P(0x5a4));g_cpu.R[15]=g_cpu.R[14];runtime_call_should_return(g_cpu.R[15]);
}
void authored_post_application(void) {
    step(P(0x600));g_cpu.R[13]-=8;bus_write_u32(g_cpu.R[13],g_cpu.R[7]);bus_write_u32(g_cpu.R[13]+4,g_cpu.R[14]);
    step(P(0x604));call(P(0x604),P(0x640));if(runtime_unwinding())return;runtime_unimplemented_op("unadmitted continuation",P(0x608));
}
void authored_post_worker(void) {
    step(P(0x640));g_cpu.R[13]-=8;bus_write_u32(g_cpu.R[13],g_cpu.R[4]);bus_write_u32(g_cpu.R[13]+4,g_cpu.R[14]);
    step(P(0x644));call(P(0x644),P(0x680));step(P(0x648));g_cpu.R[0]=1;
    step(P(0x64c));arm_set_nzc_logic(g_cpu.R[0]&0,(g_cpu.cpsr>>29)&1);step(P(0x650));g_cpu.R[15]=P(0x65c);
    runtime_call_should_return(g_cpu.R[15]);runtime_dispatch(g_cpu.R[15]);
}
void authored_post_slot(void) { step(P(0x65c));branch(P(0x668)); }
void authored_post_case(void) { step(P(0x668));g_cpu.R[4]=0x90;step(P(0x66c));branch(
#ifdef INIT_IPC_SUPPORT
    IPC_PREVIOUS_STOP
#else
    INIT_STOP
#endif
); }
void authored_post_status(void) {
    step(P(0x680));g_cpu.R[0]=runtime_mrs_cpsr();step(P(0x684));g_cpu.R[1]=g_cpu.R[0]|0x80;
    step(P(0x688));runtime_msr_cpsr(g_cpu.R[1],1);step(P(0x68c));g_cpu.R[0]&=0x80;
    step(P(0x690));g_cpu.R[15]=g_cpu.R[14];runtime_call_should_return(g_cpu.R[15]);
}
