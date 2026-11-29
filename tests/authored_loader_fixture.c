/* Authored C protocol fixture, no decoder/interpreter or original game data.
 * Separate translated authored ARM run validates the actual emitted ABI. */
#include "runtime_arm.h"
#include "probe_config.h"
#define G (INIT_ENTRY+0x80u)
#define H (INIT_ENTRY+0x100u)
#ifdef INIT_POST_SUPPORT
void authored_post_continue(void);
void authored_post_walker(void);void authored_post_callback_one(void);void authored_post_callback_two(void);
void authored_post_application(void);void authored_post_worker(void);void authored_post_status(void);
void authored_post_slot(void);void authored_post_case(void);
#ifdef INIT_IPC_SUPPORT
void authored_ipc_continue(void);
#endif
#endif
static void step(uint32_t pc) { g_cpu.R[15]=pc;++g_insn_count[0];runtime_insn_slow();runtime_tick(1); }
static void compare(uint32_t a,uint32_t b) { arm_set_nzcv_sub(a,b,a-b); }
static int zero(void) { return (g_cpu.cpsr&0x40000000u)!=0; }
static int carry(void) { return (g_cpu.cpsr&0x20000000u)!=0; }
static void call(uint32_t pc,uint32_t target) {
    g_cpu.R[14]=pc+4;g_cpu.R[15]=target;runtime_call_push_return(pc+4);
    NdsLinkSlot s={0,0,target,0};runtime_link_call(&s);
}
static void next(uint32_t target) { g_cpu.R[15]=target;NdsLinkSlot s={0,0,target,0};runtime_link_branch(&s); }
static void guard(void) {
    step(G);compare(g_cpu.R[0],0);step(G+4);
    if(zero()) { g_cpu.R[15]=g_cpu.R[14];runtime_call_should_return(g_cpu.R[15]);return; }
    step(G+8);next(G+0x40);
}
static void helper(void) {
    step(H);g_cpu.R[9]=g_cpu.R[14];step(H+4);g_cpu.R[0]=0;
    step(H+8);call(H+8,G);step(H+12);g_cpu.R[14]=g_cpu.R[9];
    step(H+16);g_cpu.R[0]=bus_read_u32(H+0xb0);
    step(H+20);g_cpu.R[1]=bus_read_u32(H+0xb4);
    step(H+24);g_cpu.R[2]=bus_read_u32(H+0xb8);
    for(;;) {
        step(H+28);compare(g_cpu.R[0],g_cpu.R[1]);step(H+32);
        if(carry()) { g_cpu.R[15]=g_cpu.R[14];runtime_call_should_return(g_cpu.R[15]);return; }
        step(H+36);g_cpu.R[3]=bus_read_u32(g_cpu.R[0]);g_cpu.R[0]+=4;
        step(H+40);g_cpu.R[4]=bus_read_u32(g_cpu.R[0]);g_cpu.R[0]+=4;
        step(H+44);g_cpu.R[5]=bus_read_u32(g_cpu.R[0]);g_cpu.R[0]+=4;
        step(H+48);g_cpu.R[6]=g_cpu.R[3];
        for(;;) {
            step(H+52);compare(g_cpu.R[4],0);
            step(H+56);if(!zero()) { g_cpu.R[7]=bus_read_u32(g_cpu.R[2]);g_cpu.R[2]+=4; }
            step(H+60);if(!zero()) { bus_write_u32(g_cpu.R[3],g_cpu.R[7]);g_cpu.R[3]+=4; }
            step(H+64);if(!zero())g_cpu.R[4]-=4;
            step(H+68);if(zero())break;
        }
        step(H+72);g_cpu.R[7]=0;
        for(;;) {
            step(H+76);compare(g_cpu.R[5],0);
            step(H+80);if(!zero()) { bus_write_u32(g_cpu.R[3],g_cpu.R[7]);g_cpu.R[3]+=4; }
            step(H+84);if(!zero())g_cpu.R[5]-=4;
            step(H+88);if(zero())break;
        }
        step(H+92);g_cpu.R[8]=g_cpu.R[6];
        for(;;) {
            step(H+96);runtime_coproc_write(15,0,7,10,4,g_cpu.R[8]);
            step(H+100);runtime_coproc_write(15,0,7,5,1,g_cpu.R[8]);
            step(H+104);runtime_coproc_write(15,0,7,14,1,g_cpu.R[8]);
            step(H+108);g_cpu.R[8]+=32;
            step(H+112);compare(g_cpu.R[8],g_cpu.R[3]);
            step(H+116);if(carry())break;
        }
        step(H+120);
    }
}
static void root(void) {
    step(INIT_ENTRY);g_cpu.R[0]=0;step(INIT_ENTRY+4);call(INIT_ENTRY+4,G);
    step(INIT_ENTRY+8);call(INIT_ENTRY+8,H);
    step(INIT_ENTRY+12);g_cpu.R[0]=bus_read_u32(INIT_ENTRY+
#ifdef INIT_POST_SUPPORT
        0x880
#else
        64
#endif
    );
    step(INIT_ENTRY+16);g_cpu.R[1]=bus_read_u32(INIT_ENTRY+
#ifdef INIT_POST_SUPPORT
        0x884
#else
        68
#endif
    );
    step(INIT_ENTRY+20);g_cpu.R[2]=0;step(INIT_ENTRY+24);
    for(;;) {
        step(INIT_ENTRY+32);compare(g_cpu.R[0],g_cpu.R[1]);step(INIT_ENTRY+36);
        if(carry())break;
        step(INIT_ENTRY+28);bus_write_u32(g_cpu.R[0],g_cpu.R[2]);g_cpu.R[0]+=4;
    }
    step(INIT_ENTRY+40);g_cpu.R[3]=7;
#ifdef INIT_POST_SUPPORT
    authored_post_continue();
#else
    next(INIT_STOP);
#endif
}
const NdsDispatchEntry g_dispatch_native_arm9_init[]={
    {INIT_ENTRY,0,root,0},{G,0,guard,0},{H,0,helper,0}
#ifdef INIT_POST_SUPPORT
    ,{INIT_ENTRY+0x500,0,authored_post_walker,0},{INIT_ENTRY+0x580,0,authored_post_callback_one,0},
    {INIT_ENTRY+0x5a0,0,authored_post_callback_two,0},{INIT_ENTRY+0x600,0,authored_post_application,0},
    {INIT_ENTRY+0x640,0,authored_post_worker,0},{INIT_ENTRY+0x680,0,authored_post_status,0},
    {INIT_ENTRY+0x65c,0,authored_post_slot,0},{INIT_ENTRY+0x668,0,authored_post_case,0}
#endif
#ifdef INIT_IPC_SUPPORT
    ,{IPC_PREVIOUS_STOP,0,authored_ipc_continue,0}
#endif
};
const unsigned g_dispatch_native_arm9_init_len=sizeof(g_dispatch_native_arm9_init)/sizeof(g_dispatch_native_arm9_init[0]);
