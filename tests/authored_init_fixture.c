/* Authored hosted protocol fixture. Local translated ARM test is separate. */
#include "runtime_arm.h"
#include "probe_config.h"
static void step(uint32_t pc) {
    g_cpu.R[15]=pc;++g_insn_count[0];runtime_insn_slow();runtime_tick(1);
}
static void next(uint32_t pc) {
    NdsLinkSlot slot={0,0,pc,0};g_cpu.R[15]=pc;runtime_link_branch(&slot);
}
static void start(void) {
    step(INIT_ENTRY);g_cpu.R[0]=bus_read_u32(INIT_ENTRY+64);
    step(INIT_ENTRY+4);g_cpu.R[1]=bus_read_u32(INIT_ENTRY+68);
    step(INIT_ENTRY+8);g_cpu.R[2]=0;
    step(INIT_ENTRY+12);next(INIT_ENTRY+20);
}
static void store(void) {
    step(INIT_ENTRY+16);
    if(!(g_cpu.cpsr&(1u<<29))) { bus_write_u32(g_cpu.R[0],g_cpu.R[2]);g_cpu.R[0]+=4; }
    next(INIT_ENTRY+20);
}
static void compare(void) {
    step(INIT_ENTRY+20);
    uint32_t a=g_cpu.R[0],b=g_cpu.R[1],v=a-b;
    g_cpu.cpsr=(g_cpu.cpsr&0x0fffffffu)|(v&0x80000000u)|(v==0?0x40000000u:0)|
        (a>=b?0x20000000u:0)|(((a^b)&(a^v)&0x80000000u)?0x10000000u:0);
    step(INIT_ENTRY+24);next(INIT_ENTRY+((g_cpu.cpsr&0x20000000u)?28:16));
}
static void finish(void) { step(INIT_ENTRY+28);g_cpu.R[3]=7;next(INIT_STOP); }
const NdsDispatchEntry g_dispatch_native_arm9_init[]={
    {INIT_ENTRY,0,start,0},{INIT_ENTRY+16,0,store,0},
    {INIT_ENTRY+20,0,compare,0},{INIT_ENTRY+28,0,finish,0}
};
const unsigned g_dispatch_native_arm9_init_len=4;
