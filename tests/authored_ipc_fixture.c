/* Authored protocol operations; never an instruction decoder. */
#include "runtime_arm.h"
#include "probe_config.h"
#define P(o) (INIT_ENTRY+(o))
static void step(uint32_t p) { g_cpu.R[15]=p;++g_insn_count[0];runtime_insn_slow();runtime_tick(1); }
void authored_ipc_continue(void) {
    step(P(0x6a0));g_cpu.R[0]=bus_read_u32(P(0x900));step(P(0x6a4));g_cpu.R[1]=bus_read_u32(P(0x904));
    step(P(0x6a8));bus_write_u16(g_cpu.R[0],(uint16_t)g_cpu.R[1]);
    step(P(0x6ac));g_cpu.R[0]=bus_read_u32(P(0x908));step(P(0x6b0));g_cpu.R[2]=bus_read_u16(g_cpu.R[0]);
    step(P(0x6b4));g_cpu.R[1]=0;step(P(0x6b8));bus_write_u16(g_cpu.R[0],0);
    step(P(0x6bc));g_cpu.R[0]=bus_read_u32(P(0x90c));step(P(0x6c0));g_cpu.R[3]=bus_read_u32(g_cpu.R[0]);
    step(P(0x6c4));g_cpu.R[1]=bus_read_u32(P(0x910));step(P(0x6c8));bus_write_u32(g_cpu.R[0],g_cpu.R[1]);
    step(P(0x6cc));g_cpu.R[0]=bus_read_u32(P(0x914));step(P(0x6d0));g_cpu.R[4]=bus_read_u32(g_cpu.R[0]);
    step(P(0x6d4));g_cpu.R[4]|=0x40000;step(P(0x6d8));bus_write_u32(g_cpu.R[0],g_cpu.R[4]);
    step(P(0x6dc));g_cpu.R[2]=0xffffffffu;step(P(0x6e0));g_cpu.R[6]=g_cpu.R[2]*g_cpu.R[4]+g_cpu.R[3];
    step(P(0x6e4));g_cpu.R[1]=bus_read_u32(P(0x918));
    step(P(0x6e8));bus_write_u32(g_cpu.R[1],g_cpu.R[2]);bus_write_u32(g_cpu.R[1]+4,g_cpu.R[3]);
    step(P(0x6ec));g_cpu.R[15]=INIT_STOP;NdsLinkSlot s={0,0,INIT_STOP,0};runtime_link_branch(&s);
}
