/* Narrow authored-only bridge. Admission metadata covers ONLY the fixed samples.
 * Unknown operations fail; this is not an original-bank runtime adapter. */
#include "runtime_arm.h"
#include "ivalice_native_context.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdnoreturn.h>
#include <string.h>
#include "abi_globals.inc"
#define BASE 0x02010000u
extern const NdsDispatchEntry g_dispatch_authored_cpu0[],g_dispatch_authored_cpu1[];
extern const unsigned g_dispatch_authored_cpu0_len,g_dispatch_authored_cpu1_len;
extern const unsigned authored_cpu0_metadata,authored_cpu1_metadata;
unsigned authored_cpu0_static(void);unsigned authored_cpu1_static(void);
NdsCpu g_nds_active;
static IvnWorld world;
static uint8_t bytes[2048],state[2048],permissions[2048];
static IvnRegion region;static IvnMap maps[2];static IvnTarget targets[3];
static unsigned active,last_pc,refills[2],stores[2];static uint64_t cycles[2];
static noreturn void stop(const char* s) { fprintf(stderr,"AUTHORED_BANK_REJECT: %s\n",s);exit(86); }
static void check(IvnResult r) { if(r!=IVN_OK)stop(ivn_result_name(r)); }
static void require(int condition) { if(!condition){fprintf(stderr,"AUTHORED_BANK_MISMATCH\n");exit(2);} }
static void metadata(unsigned c) {
    unsigned declared=c?authored_cpu1_metadata:authored_cpu0_metadata;
    unsigned compiled=c?authored_cpu1_static():authored_cpu0_static();
    if(c!=declared || c!=compiled || world.cpu[c].id!=c)stop("bank/context/static CPU mismatch");
}
static void setup(void) {
    memset(&world,0,sizeof(world));memset(bytes,0xa5,sizeof(bytes));memset(state,IVN_KNOWN,sizeof(state));
    memset(permissions,IVN_R|IVN_W,sizeof(permissions));memset(permissions,IVN_R|IVN_X,256);
    bytes[96]=3;bytes[97]=0xdf;bytes[98]=0x70;bytes[99]=0x47;
    region=(IvnRegion){0x1000,2048,bytes,state,permissions};
    maps[0]=(IvnMap){0,BASE,0x1000,2048,7};maps[1]=(IvnMap){1,BASE,0x1000,2048,7};
    targets[0]=(IvnTarget){1,BASE+32,0,31};targets[1]=(IvnTarget){1,BASE+96,1,31};targets[2]=(IvnTarget){1,BASE+4,0,31};
    world.regions=&region;world.region_count=1;world.maps=maps;world.map_count=2;world.targets=targets;world.target_count=3;
    world.event_limit=100;world.time_limit=100;world.turn_limit=100;world.quantum[0]=world.quantum[1]=1;world.external_quiescent=1;
    world.ipc.known=IVALICE_IPC_KNOWN_ALL;world.ipc.event_limit=100;world.ipc.count[0]=world.ipc.count[1]=1;
    world.ipc.queue[0][0]=0x123;world.ipc.queue[1][0]=0x456;world.ipc.interrupt_flags[0]=0x100;
    world.delay=(IvnDelaySite){1,1,BASE+96,1,31,0xdf03,BASE+0x4c0,0x40,BASE+0x400,0x60};
    for(unsigned c=0;c<2;++c) {
        IvaliceNativeCpuContext* p=&world.cpu[c];uint32_t lo=BASE+(c?0x400:0x200);
        p->id=c;p->known=0xffff;p->flags_known=IVN_FLAGS;p->cpsr=0xdf;p->frame_limit=4;p->step_limit=100;p->memory_limit=100;p->delay_limit=20;
        for(unsigned r=0;r<16;++r)p->r[r]=(c+1)*0x100+r;
        p->r[13]=lo+0x60;p->r[14]=BASE+128;p->r[15]=BASE;
        p->banks[0]=(IvnBank){p->r[13],p->r[14],3,0,0,lo,lo+128};
        p->banks[1]=(IvnBank){lo+192,0,3,0,0,lo+128,lo+192};p->banks[2]=(IvnBank){lo+256,0,3,0,0,lo+192,lo+256};
    }
    check(ivn_prepare(&world));memset(&g_cpu,0,sizeof(g_cpu));g_insn_count[0]=g_insn_count[1]=0;
    g_nds_fast_limit=1000;g_nds_unwinding=0;g_insn_hook_armed=1;g_arm9_code_pub_gen=g_cp15_timing_generation=1;
    g_arm9_code_class_shift=0;g_arm9_itcm_code_limit=0;memset(refills,0,sizeof(refills));memset(stores,0,sizeof(stores));memset(cycles,0,sizeof(cycles));last_pc=0;
}
static void bind(unsigned cpu,uint32_t pc,unsigned thumb) {
    metadata(cpu);active=cpu;g_nds_active=(NdsCpu)cpu;world.cpu[cpu].r[15]=pc;
    world.cpu[cpu].cpsr=(world.cpu[cpu].cpsr&~32u)|(thumb<<5);
    memcpy(g_cpu.R,world.cpu[cpu].r,sizeof(g_cpu.R));g_cpu.cpsr=world.cpu[cpu].cpsr;
    g_runtime_cycles=cycles[cpu];g_nds_unwinding=0;last_pc=0;
}
static void publish(void) {
    IvaliceNativeCpuContext* p=&world.cpu[active];
    if(last_pc==BASE || last_pc==BASE+64)p->known|=1;
    if(last_pc==BASE+4 || last_pc==BASE+66)p->known|=2;
    memcpy(p->r,g_cpu.R,sizeof(g_cpu.R));p->cpsr=g_cpu.cpsr;cycles[active]=g_runtime_cycles;
}
static void dispatch(unsigned cpu,uint32_t pc,unsigned thumb) {
    const NdsDispatchEntry* table=cpu?g_dispatch_authored_cpu1:g_dispatch_authored_cpu0;
    unsigned n=cpu?g_dispatch_authored_cpu1_len:g_dispatch_authored_cpu0_len;
    for(unsigned i=0;i<n;++i)if(table[i].addr==pc && table[i].thumb==thumb) { bind(cpu,pc,thumb);table[i].fn();if(!world.cpu[cpu].blocked)publish();return; }
    stop("authored dispatch");
}
void runtime_insn_slow(void) {
    publish();last_pc=g_cpu.R[15];uint32_t v;
    if(world.cpu[active].steps>=world.cpu[active].step_limit)stop("instruction LIMIT");
    ++world.cpu[active].steps;
    if(last_pc==BASE || last_pc==BASE+64)return; /* Immediate MOVS: no consumed old flags. */
    if(last_pc==BASE+4 || last_pc==BASE+66) { check(ivn_read_flags(&world,active,IVN_C,&v));check(ivn_read_reg(&world,active,1,&v));return; }
    if(last_pc==BASE+8 || last_pc==BASE+68) { check(ivn_read_reg(&world,active,1,&v));check(ivn_read_reg(&world,active,2,&v));return; }
    if(last_pc==BASE+12 || last_pc==BASE+70 || last_pc==BASE+98) { check(ivn_read_reg(&world,active,14,&v));return; }
    if(last_pc==BASE+96 && active==1)return;
    stop("unadmitted authored instruction");
}
void arm_set_nzc_logic(uint32_t value,uint32_t carry) {
    (void)carry;uint32_t f=(value&IVN_N)|(value==0?IVN_Z:0);
    check(ivn_write_flags(&world,active,IVN_N|IVN_Z,f));g_cpu.cpsr=world.cpu[active].cpsr;
}
void arm_set_nzcv_adc(uint32_t a,uint32_t b,uint32_t carry,uint32_t value) {
    uint32_t f=(value&IVN_N)|(value==0?IVN_Z:0)|(((uint64_t)a+b+carry)>>32?IVN_C:0)|((~(a^b)&(a^value)&IVN_N)?IVN_V:0);
    check(ivn_write_flags(&world,active,IVN_FLAGS,f));g_cpu.cpsr=world.cpu[active].cpsr;
}
uint32_t arm9_refill_cycles(uint32_t pc) { (void)pc;if(active!=0)stop("ARM9 refill in ARM7");++refills[0];return 1; }
uint32_t arm7_refill_cycles(uint32_t pc) { (void)pc;if(active!=1)stop("ARM7 refill in ARM9");++refills[1];return 3; }
uint32_t arm7_cycle_combine(uint32_t flat,uint32_t data,uint32_t load,uint32_t internal) { (void)data;(void)load;(void)internal;if(active!=1)stop("ARM7 timing in ARM9");return flat; }
uint32_t runtime_mem_cycles_slow(uint32_t a,uint32_t n,uint32_t seq) { (void)a;(void)n;(void)seq;return 2; }
uint32_t runtime_code_cycles(uint32_t pc) { (void)pc;return 1; }
void bus_write_u32_slow(uint32_t a,uint32_t v) { publish();check(ivn_write_memory(&world,active,a,4,v));++stores[active]; }
int runtime_call_should_return(uint32_t pc) {
    if(last_pc==BASE+98) { check(ivn_bx_return(&world,active));require(world.cpu[active].r[15]==pc);return 1; }
    if(pc!=BASE+128)stop("authored return");return 1;
}
void runtime_swi(uint32_t service) {
    /* The pinned emitter advances ABI PC before the hook; the manifest's
     * instruction site remains last_pc. Neither value is guessed from LR. */
    publish();world.cpu[active].r[15]=last_pc;
    check(ivn_delay_begin(&world,active,service));g_nds_unwinding=1;
}
/* Additional banks are compiled alongside the original fixed samples. Their
 * hooks remain tripwires in this intentionally narrow older adapter. */
void runtime_call_push_return(uint32_t p) {(void)p;stop("unadmitted call");}
void runtime_call_cancel_return(uint32_t p) {(void)p;stop("unadmitted call cancellation");}
void runtime_link_call(NdsLinkSlot* s) {(void)s;stop("unadmitted call link");}
void runtime_msr_cpsr(uint32_t v,uint32_t mask) {(void)v;(void)mask;stop("unadmitted status write");}
uint32_t runtime_mrs_cpsr(void) {stop("unadmitted status read");}
uint8_t bus_read_u8_slow(uint32_t a) {(void)a;stop("unadmitted byte read");}
uint16_t bus_read_u16_slow(uint32_t a) {(void)a;stop("unadmitted halfword read");}
uint32_t bus_read_u32_slow(uint32_t a) {(void)a;stop("unadmitted word read");}
void bus_write_u8_slow(uint32_t a,uint8_t v) {(void)a;(void)v;stop("unadmitted byte store");}
void bus_write_u16_slow(uint32_t a,uint16_t v) {(void)a;(void)v;stop("unadmitted halfword store");}
void arm_set_nzcv_sub(uint32_t a,uint32_t b,uint32_t v) {(void)a;(void)b;(void)v;stop("unadmitted subtraction flags");}
uint32_t runtime_mul_cycles(uint32_t a,uint32_t b,uint32_t c) {(void)a;(void)b;(void)c;stop("unadmitted multiply timing");}
uint32_t arm_shift_lsl(uint32_t v,uint32_t n,int c) {(void)v;(void)n;(void)c;stop("unadmitted shift");}
bool runtime_slice_yield(void) {stop("unadmitted slice");}
void runtime_tick_slow(uint32_t cycles_) { (void)cycles_;stop("timing budget"); }
bool runtime_should_yield_slow(void) { stop("unexpected yield"); }
void runtime_dispatch_bad_entry(uint32_t pc) {(void)pc;stop("bad entry");}
void runtime_dispatch_with_exchange(uint32_t pc) {(void)pc;stop("unadmitted transfer");}
void runtime_link_fallthrough(NdsLinkSlot* s) {(void)s;stop("fallthrough");}
void runtime_live_transfer_slow(uint32_t a,uint32_t b,uint32_t k) {(void)a;(void)b;(void)k;stop("unexpected transfer hook");}
void runtime_unimplemented_op(const char* op,uint32_t pc) {(void)op;(void)pc;stop("unsupported operation");}
void runtime_note_live_write(uint32_t a,uint32_t n,uint32_t old,uint32_t v) {(void)a;(void)n;(void)old;(void)v;stop("live code write");}
void runtime_note_code_write_pages(const uint32_t* first,uint32_t count) {(void)first;(void)count;stop("unchecked fast memory write");}
void runtime_trace_event_slow(uint32_t kind,uint32_t pc,uint32_t a,uint32_t v,uint32_t n) {(void)kind;(void)pc;(void)a;(void)v;(void)n;stop("unexpected trace hook");}
int main(int argc,char** argv) {
    setup();metadata(0);metadata(1);
    if(argc>1 && !strcmp(argv[1],"--identity-only"))return 0;
    if(argc>1 && !strcmp(argv[1],"--unknown-carry")) { world.cpu[1].flags_known=0;world.cpu[1].r[1]=4;world.cpu[1].r[2]=BASE+0x100;dispatch(1,BASE+64,1);return 2; }
    if(argc>1 && !strcmp(argv[1],"--unknown-register")) { world.cpu[1].known&=~2u;world.cpu[1].r[2]=BASE+0x100;dispatch(1,BASE,0);return 2; }
    if(argc>1 && !strcmp(argv[1],"--step-limit")) { world.cpu[1].step_limit=1;dispatch(1,BASE,0);return 2; }
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned thumb=0;thumb<2;++thumb)for(unsigned carry=0;carry<2;++carry) {
        setup();IvaliceNativeCpuContext* p=&world.cpu[cpu];IvaliceNativeCpuContext peer=world.cpu[cpu^1];
        p->r[1]=thumb?4:10;p->r[2]=BASE+0x100+4*cpu;p->cpsr=0xdf|(carry?IVN_C:0);p->r[14]=BASE+128;
        dispatch(cpu,BASE+(thumb?64:0),thumb);uint32_t v=0;check(ivn_read_memory(&world,cpu,p->r[2],4,0,&v));
        require(v==(thumb?8u:10u)+carry && p->r[0]==0 && p->r[1]==v && !(p->cpsr&IVN_FLAGS));
        require(g_insn_count[cpu]==4 && g_insn_count[cpu^1]==0 && stores[cpu]==1 && stores[cpu^1]==0 && refills[cpu]==1 && refills[cpu^1]==0);
        require(!memcmp(&peer,&world.cpu[cpu^1],sizeof(peer)));
    }
    setup();world.cpu[0].r[1]=10;world.cpu[0].r[2]=BASE+0x100;dispatch(0,BASE,0);
    IvaliceNativeCpuContext cpu0=world.cpu[0];uint32_t shared=0;
    check(ivn_read_memory(&world,1,BASE+0x100,4,0,&shared));require(shared==10);
    world.cpu[1].r[1]=shared;world.cpu[1].r[2]=BASE+0x100;dispatch(1,BASE+64,1);
    require(!memcmp(&cpu0,&world.cpu[0],sizeof(cpu0)) && g_insn_count[0]==4 && g_insn_count[1]==4);
    check(ivn_read_memory(&world,0,BASE+0x100,4,0,&shared));require(shared==20);
    setup();check(ivn_call(&world,1,BASE+32,BASE+4));check(ivn_tail(&world,1,BASE+97));check(ivn_write_reg(&world,1,0,3));
    IvaliceIpcState before=world.ipc;dispatch(1,BASE+96,1);require(world.cpu[1].blocked && world.cpu[1].depth==1 && g_insn_count[1]==1);
    check(ivn_advance(&world,3));require(world.cpu[1].r[15]==BASE+98 && world.cpu[1].depth==1 && !world.cpu[1].flags_known);
    dispatch(1,BASE+98,1);require(world.cpu[1].depth==0 && world.cpu[1].r[15]==BASE+4 && !(world.cpu[1].cpsr&32) && g_insn_count[1]==2);
    require(!memcmp(&before,&world.ipc,sizeof(before)));printf("AUTHORED_TRANSLATED_CPUS_PASS numeric_cases=8 delay_wrapper=1\n");return 0;
}
