/* Project-owned strict pair runtime/harness. No DS runner/interpreter/fallback.
 * Same C11 source is built on Windows/Linux; original cases/banks stay private. */
#include "runtime_arm.h"
#include "probe_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi_globals.inc"
#define GUARD 16u
typedef struct PairEvent { uint32_t kind,target,depth,registers[16],flags; } PairEvent;
typedef struct PairCase {
    uint32_t inputs[13],flags,registers[16],stack[PAIR_STACK_SIZE];
    PairEvent events[8];uint32_t event_count,reads,writes,instructions;
} PairCase;
static const PairCase cases[]={
#include "pair_cases.inc"
};
static uint8_t stack_bytes[PAIR_STACK_SIZE+2*GUARD],initialized[PAIR_STACK_SIZE];
static uint32_t frames[8],depth,event_index,reads,writes,maximum_depth;
static const PairCase* current;
static int wrong_event;
static void forbidden(const char* message) { fprintf(stderr,"FORBIDDEN_SERVICE: %s\n",message);exit(86); }
static void mismatch(const char* message) { fprintf(stderr,"RESULT_MISMATCH: %s\n",message);exit(2); }
static uint8_t* checked(uint32_t address,uint32_t width,int writing) {
    if(width!=4 || address%4 || address<PAIR_STACK_BASE ||
       (uint64_t)(address-PAIR_STACK_BASE)+width>PAIR_STACK_SIZE)forbidden("stack bounds/alignment");
    if(!g_runtime_deep_trace)forbidden("unchecked bus policy");
    uint32_t offset=address-PAIR_STACK_BASE;
    for(unsigned i=0;i<width;++i) {
        if(!writing && !initialized[offset+i])forbidden("uninitialized stack read");
        if(writing)initialized[offset+i]=1;
    }
    return stack_bytes+GUARD+offset;
}
uint32_t bus_read_u32_slow(uint32_t a) { uint8_t* p=checked(a,4,0);++reads;return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
void bus_write_u32_slow(uint32_t a,uint32_t v) { uint8_t* p=checked(a,4,1);++writes;for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(v>>(8*i)); }
uint16_t bus_read_u16_slow(uint32_t a) { (void)a;forbidden("unsupported memory width");return 0; }
uint8_t bus_read_u8_slow(uint32_t a) { (void)a;forbidden("unsupported memory width");return 0; }
void bus_write_u16_slow(uint32_t a,uint16_t v) { (void)a;(void)v;forbidden("unsupported memory width"); }
void bus_write_u8_slow(uint32_t a,uint8_t v) { (void)a;(void)v;forbidden("unsupported memory width"); }
uint32_t runtime_mem_cycles_slow(uint32_t a,uint32_t width,uint32_t sequential) {
    (void)sequential;
    if(width!=4 || a%4 || a<PAIR_STACK_BASE || a>PAIR_STACK_TOP-4)forbidden("memory timing address");
    return 1; /* Test bookkeeping, not a DS timing claim. */
}
static void check_event(uint32_t kind,uint32_t target) {
    if(!current || event_index>=current->event_count)mismatch("unexpected event");
    const PairEvent* expected=&current->events[event_index];
    uint32_t expected_target=expected->target ^ ((wrong_event && event_index==0)?4u:0u);
    if(kind!=expected->kind || target!=expected_target || depth!=expected->depth ||
       memcmp(g_cpu.R,expected->registers,sizeof(g_cpu.R)) || g_cpu.cpsr!=expected->flags)mismatch("boundary CPU/return event");
    ++event_index;
}
void runtime_call_push_return(uint32_t pc) {
    if(depth!=1 || depth>=sizeof(frames)/sizeof(frames[0]))forbidden("call depth");
    if(pc!=PAIR_CALL_RETURN || g_cpu.R[14]!=pc || g_cpu.R[15]!=PAIR_CALLEE || (g_cpu.cpsr&CPSR_T_BIT))forbidden("invalid call state");
    frames[depth++]=pc;if(depth>maximum_depth)maximum_depth=depth;
}
int runtime_call_should_return(uint32_t pc) {
    if(!depth)forbidden("return underflow");
    if(pc!=frames[depth-1] || g_cpu.R[15]!=pc || (g_cpu.cpsr&CPSR_T_BIT))forbidden("return order/state");
    --depth;check_event(2,pc);return 1;
}
void runtime_call_cancel_return(uint32_t pc) { (void)pc;forbidden("cancelled return/unwind"); }
void runtime_link_call(NdsLinkSlot* slot) {
    if(slot->target_pc!=PAIR_CALLEE)forbidden("unknown call target");
    if(depth!=2 || frames[depth-1]!=PAIR_CALL_RETURN || g_cpu.R[15]!=PAIR_CALLEE)forbidden("call without return frame");
    void (*entry)(void)=NULL;
    for(unsigned i=0;i<g_dispatch_native_arm9_pair_len;++i) {
        if(g_dispatch_native_arm9_pair[i].addr==PAIR_CALLEE && !g_dispatch_native_arm9_pair[i].thumb) {
            if(entry)forbidden("duplicate callee entry");entry=g_dispatch_native_arm9_pair[i].fn;
        }
    }
    if(!entry)forbidden("missing callee");
    check_event(1,PAIR_CALLEE);entry();
    if(depth!=1 || g_cpu.R[15]!=PAIR_CALL_RETURN || g_nds_unwinding)forbidden("callee did not return correctly");
}
void runtime_dispatch(uint32_t p) { (void)p;forbidden("unknown dispatch"); }
void runtime_dispatch_with_exchange(uint32_t p) { (void)p;forbidden("unknown dispatch"); }
void runtime_dispatch_miss(uint32_t p) { (void)p;forbidden("dispatch miss"); }
void runtime_dispatch_bad_entry(uint32_t p) { (void)p;forbidden("bad entry"); }
void runtime_link_branch(NdsLinkSlot* s) { (void)s;forbidden("external branch"); }
void runtime_link_fallthrough(NdsLinkSlot* s) { (void)s;forbidden("external fallthrough"); }
void runtime_tick_slow(uint32_t cycles) { (void)cycles;forbidden("cycle budget"); }
bool runtime_should_yield_slow(void) { forbidden("cycle budget");return true; }
void runtime_insn_slow(void) { if(g_insn_count[0]>128 || g_insn_count[1])forbidden("instruction budget"); }
uint32_t runtime_code_cycles(uint32_t pc) { (void)pc;forbidden("code timing");return 0; }
uint32_t arm9_refill_cycles(uint32_t pc) {
    if(pc!=PAIR_CALLEE && pc!=PAIR_CALL_RETURN && pc!=PAIR_RETURN)forbidden("unexpected refill target");return 1;
}
void runtime_unimplemented_op(const char* op,uint32_t pc) { (void)op;(void)pc;forbidden("unsupported operation"); }
void runtime_live_transfer_slow(uint32_t a,uint32_t b,uint32_t c) { (void)a;(void)b;(void)c;forbidden("transfer trace hook"); }
void runtime_note_code_write_pages(const uint32_t* p,uint32_t n) { (void)p;(void)n;forbidden("fast-window write"); }
void runtime_note_live_write(uint32_t a,uint32_t w,uint32_t old,uint32_t v) { (void)a;(void)w;(void)old;(void)v;forbidden("fast-window write"); }
void runtime_trace_event_slow(uint32_t kind,uint32_t pc,uint32_t a,uint32_t v,uint32_t width) {
    (void)pc;(void)v;
    if(kind!=RUNTIME_TRACE_MEM_WRITE || width!=4 || a%4 || a<PAIR_STACK_BASE || a>PAIR_STACK_TOP-4)forbidden("unexpected trace event");
}
static void no_carry(int update) { if(update)forbidden("flag-changing shift"); }
uint32_t arm_shift_lsl(uint32_t v,uint32_t n,int c) { no_carry(c);return n<32?v<<n:0; }
uint32_t arm_shift_lsr(uint32_t v,uint32_t n,int c) { no_carry(c);return n<32?v>>n:0; }
uint32_t arm_shift_asr(uint32_t v,uint32_t n,int c) { no_carry(c);if(!n)return v;if(n>=32)return v&0x80000000u?UINT32_MAX:0;return (v>>n)|(v&0x80000000u?UINT32_MAX<<(32-n):0); }
uint32_t arm_shift_ror(uint32_t v,uint32_t n,int c) { no_carry(c);n&=31;return n?(v>>n)|(v<<(32-n)):v; }

int main(int argc,char** argv) {
    g_runtime_deep_trace=1;
    if(argc==2) {
        if(!strcmp(argv[1],"--unknown-target")) { NdsLinkSlot s={0};runtime_link_call(&s); }
        if(!strcmp(argv[1],"--return-underflow"))runtime_call_should_return(PAIR_RETURN);
        if(!strcmp(argv[1],"--wrong-return-order")) { frames[0]=PAIR_RETURN;frames[1]=PAIR_CALL_RETURN;depth=2;g_cpu.R[15]=PAIR_RETURN;runtime_call_should_return(PAIR_RETURN); }
        if(!strcmp(argv[1],"--call-depth")) { depth=2;runtime_call_push_return(PAIR_CALL_RETURN); }
        if(!strcmp(argv[1],"--stack-oob"))bus_write_u32_slow(PAIR_STACK_TOP,0);
        if(!strcmp(argv[1],"--stack-unaligned"))bus_write_u32_slow(PAIR_STACK_BASE+1,0);
        if(!strcmp(argv[1],"--stack-uninitialized"))bus_read_u32_slow(PAIR_STACK_BASE);
        if(!strcmp(argv[1],"--unknown-dispatch"))runtime_dispatch(0);
        if(!strcmp(argv[1],"--unsupported"))runtime_unimplemented_op("control",0);
        if(!strcmp(argv[1],"--cycle-budget")) { g_nds_fast_limit=0;runtime_tick(1); }
        if(!strcmp(argv[1],"--instruction-budget")) { g_insn_count[0]=129;runtime_insn_slow(); }
    }
    for(unsigned c=0;c<sizeof(cases)/sizeof(cases[0]);++c) {
        current=&cases[c];memset(&g_cpu,0,sizeof(g_cpu));
        memcpy(g_cpu.R,current->inputs,sizeof(current->inputs));
        g_cpu.R[13]=PAIR_STACK_TOP;g_cpu.R[14]=PAIR_RETURN;g_cpu.R[15]=PAIR_CALLER;g_cpu.cpsr=current->flags|0x1fu;
        ArmCpuState expected=g_cpu;memcpy(expected.R,current->registers,sizeof(expected.R));
        if(argc==2 && !strcmp(argv[1],"--wrong-answer"))expected.R[0]^=1;
        wrong_event=argc==2 && !strcmp(argv[1],"--wrong-event");
        memset(stack_bytes,0xCD,sizeof(stack_bytes));memset(initialized,0,sizeof(initialized));
        depth=1;frames[0]=PAIR_RETURN;maximum_depth=1;event_index=reads=writes=0;
        g_insn_count[0]=g_insn_count[1]=0;g_runtime_cycles=0;g_nds_fast_limit=4096;g_nds_unwinding=0;
        g_arm9_code_pub_gen=g_cp15_timing_generation=1;g_arm9_code_class_shift=0;g_arm9_itcm_code_limit=0;g_insn_hook_armed=1;
        void (*entry)(void)=NULL;
        for(unsigned i=0;i<g_dispatch_native_arm9_pair_len;++i)if(g_dispatch_native_arm9_pair[i].addr==PAIR_CALLER && !g_dispatch_native_arm9_pair[i].thumb) {
            if(entry)forbidden("duplicate caller entry");entry=g_dispatch_native_arm9_pair[i].fn;
        }
        if(!entry)forbidden("missing caller entry");entry();
        if(argc==2 && !strcmp(argv[1],"--corrupt-stack"))stack_bytes[0]^=1;
        if(memcmp(&expected,&g_cpu,sizeof(expected)))mismatch("final CPU state");
        for(unsigned i=0;i<sizeof(stack_bytes);++i) {
            uint8_t want=(i<GUARD || i>=GUARD+PAIR_STACK_SIZE)?0xCD:(uint8_t)current->stack[i-GUARD];
            if(stack_bytes[i]!=want)mismatch("stack/canary contents");
        }
        if(depth || maximum_depth!=2 || event_index!=current->event_count || reads!=current->reads || writes!=current->writes ||
            g_insn_count[0]!=current->instructions || g_insn_count[1] || g_nds_unwinding)mismatch("execution/call/memory counts");
    }
    printf("NATIVE_PAIR_PASS cases=%u max_depth=2 checked_stack=1 strict_return_order=1 interpreter_linked=0\n",(unsigned)(sizeof(cases)/sizeof(cases[0])));
    return 0;
}
