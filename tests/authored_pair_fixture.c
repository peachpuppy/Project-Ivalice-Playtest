/* Authored C-only protocol fixture for hosted checks. No game inputs/codegen.
 * Local translated authored ARM fixtures separately validate emitted ABI calls. */
#include "runtime_arm.h"
#include "probe_config.h"
static void step(uint32_t pc) {
    g_cpu.R[15]=pc;if(runtime_should_yield())return;
    ++g_insn_count[0];runtime_insn_slow();runtime_tick(1);
}
static void authored_callee(void) {
    step(PAIR_CALLEE);g_cpu.R[0]+=g_cpu.R[1];
    step(PAIR_CALLEE+4);g_cpu.R[15]=g_cpu.R[14];
    runtime_call_should_return(g_cpu.R[15]);
}
static void authored_caller(void) {
    step(PAIR_CALLER);g_cpu.R[13]-=8;
    bus_write_u32(g_cpu.R[13],g_cpu.R[4]);bus_write_u32(g_cpu.R[13]+4,g_cpu.R[14]);
    step(PAIR_CALLER+4);g_cpu.R[4]=g_cpu.R[0];
    step(PAIR_CALLER+8);g_cpu.R[14]=PAIR_CALL_RETURN;g_cpu.R[15]=PAIR_CALLEE;
    runtime_call_push_return(PAIR_CALL_RETURN);
    NdsLinkSlot slot={0,0,PAIR_CALLEE,0};runtime_link_call(&slot);
    step(PAIR_CALLER+12);g_cpu.R[0]+=g_cpu.R[4];
    step(PAIR_CALLER+16);g_cpu.R[4]=bus_read_u32(g_cpu.R[13]);g_cpu.R[15]=bus_read_u32(g_cpu.R[13]+4);g_cpu.R[13]+=8;
    runtime_call_should_return(g_cpu.R[15]);
}
const NdsDispatchEntry g_dispatch_native_arm9_pair[]={
    {PAIR_CALLER,0,authored_caller,0},{PAIR_CALLEE,0,authored_callee,0}
};
const unsigned g_dispatch_native_arm9_pair_len=2;
