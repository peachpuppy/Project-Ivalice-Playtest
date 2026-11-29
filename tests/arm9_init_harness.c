/* Project-owned bounded basic-block runtime. No interpreter, DS devices or OS API.
 * Expected traces are independently computed data, never executed guest code. */
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "runtime_arm.h"
#include "probe_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi_globals.inc"
#ifdef INIT_IPC_SUPPORT
#include "ivalice_ipc.h"
#include "ipc_expected.inc"
#ifdef INIT_CHECKED_HANDOFF
#include "ivalice_native_handoff.h"
static uint32_t handoff_frame_sp[8];
#endif
static IvaliceIpcState ipc_state;
static uint32_t ipc_event;
static int ipc_wrong_event;
#endif
#define GUARD 16u
typedef struct InitCase {
    uint32_t flags,poison,zero_output,registers[16],final_flags,instructions,reads,writes;
    const char* trace;
    uint32_t literals[INIT_LITERAL_COUNT];
} InitCase;
static const InitCase cases[]={
#include "init_cases.inc"
};
#ifdef INIT_LOADER_SUPPORT
#include "loader_expected.inc"
#endif
static struct { uint8_t *bytes,*initialized;
#ifdef INIT_LOADER_SUPPORT
    uint8_t* maintenance;
#endif
} regions[INIT_REGION_COUNT];
static const InitCase* current;
static FILE* trace_file;
static uint32_t reads,writes,active_block,pending,queued,transfers;
static int bad_trace;
#ifdef INIT_LOADER_SUPPORT
static uint32_t case_index,event_index,depth,frames[8],maximum_depth,last_instruction;
static uint32_t instruction_hash,processor_hash,processor_count,write_epoch,visible_epoch;
static int wrong_checkpoint,skip_publication,skip_maintenance;
#ifdef INIT_POST_SUPPORT
static int post_suspended;
static uint32_t status_reads,status_writes,indirect_transfers;
#endif
#endif
static void forbidden(const char* s) { fprintf(stderr,"FORBIDDEN_SERVICE: %s\n",s);exit(86); }
static void mismatch(const char* s) { fprintf(stderr,"RESULT_MISMATCH: %s\n",s);exit(2); }
#ifdef INIT_IPC_SUPPORT
static int ipc_port(uint32_t a) { return a==0x04000184u || a==0x04000208u || a==0x04000210u || a==0x04000214u; }
static uint32_t ipc_access(uint32_t a,uint32_t width,int writing,uint32_t value) {
    if(writing && a==0x04000208u && value)forbidden("unsupported IRQ delivery");
    IvaliceIpcResult r=writing?ivalice_ipc_write(&ipc_state,0,a,width,value):ivalice_ipc_read(&ipc_state,0,a,width,&value);
    if(r!=IVALICE_IPC_OK)forbidden("IPC state/operation/budget");
    if(ipc_event>=ipc_trace_lengths[case_index])mismatch("IPC event count");
    const uint32_t* e=ipc_traces[case_index][ipc_event++];
    if(e[0]!=(uint32_t)writing || e[1]!=0 || e[2]!=a || e[3]!=width || e[4]!=value || ipc_wrong_event)mismatch("IPC event state");
    return value;
}
#endif
void arm_set_nzcv_sub(uint32_t a,uint32_t b,uint32_t result) {
    g_cpu.cpsr=(g_cpu.cpsr&0x0fffffffu)|(result&0x80000000u)|(result==0?0x40000000u:0)|
        (a>=b?0x20000000u:0)|(((a^b)&(a^result)&0x80000000u)?0x10000000u:0);
}
void arm_set_nz(uint32_t result) {
    g_cpu.cpsr=(g_cpu.cpsr&0x3fffffffu)|(result&0x80000000u)|(result==0?0x40000000u:0);
}
void arm_set_nzc_logic(uint32_t result,uint32_t carry) {
    g_cpu.cpsr=(g_cpu.cpsr&0x1fffffffu)|(result&0x80000000u)|(result==0?0x40000000u:0)|((carry&1u)<<29);
}
static uint32_t mapped(uint32_t address,uint32_t width) {
#ifdef INIT_POST_SUPPORT
    if(address>=0x027e0000u && (uint64_t)address+width<=0x027e4000u)return address;
    if(address>=0x02000000u && address<0x03000000u) {
        uint32_t physical=0x02000000u+((address-0x02000000u)&0x3fffffu);
        if((uint64_t)physical+width>0x02400000u)forbidden("mirror boundary");return physical;
    }
#else
    (void)width;
#endif
    return address;
}
static uint8_t* checked_width(uint32_t address,uint32_t width,int writing) {
    if(address%width)forbidden("memory alignment");
    if(!g_runtime_deep_trace)forbidden("unchecked bus policy");
    for(unsigned r=0;r<INIT_REGION_COUNT;++r) {
        uint32_t base=region_specs[r][0],size=region_specs[r][1];
        if(address>=base && (uint64_t)address+width<=(uint64_t)base+size) {
            uint32_t off=address-base;
            for(unsigned i=0;i<width;++i) {
                if(!writing && !regions[r].initialized[off+i])forbidden("uninitialized RAM read");
                if(writing)regions[r].initialized[off+i]=1;
            }
#ifdef INIT_LOADER_SUPPORT
            if(writing)regions[r].maintenance[(address-(base&~31u))/32]=0;
#endif
            return regions[r].bytes+GUARD+off;
        }
    }
    forbidden("memory bounds/readonly");return NULL;
}
static uint8_t* checked(uint32_t address,int writing) { return checked_width(address,4,writing); }
uint32_t bus_read_u32_slow(uint32_t a) {
#ifdef INIT_IPC_SUPPORT
    if(ipc_port(a)) { ++reads;return ipc_access(a,4,0,0); }
#endif
    a=mapped(a,4);++reads;
#ifdef INIT_LOADER_SUPPORT
    /* Writable source aliases must read current backing, never stale literals. */
    for(unsigned i=0;i<INIT_REGION_COUNT;++i)if(a>=region_specs[i][0] && (uint64_t)a+4<=(uint64_t)region_specs[i][0]+region_specs[i][1]) {
        uint8_t* p=checked(a,0);return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
    }
#endif
    for(unsigned i=0;i<INIT_LITERAL_COUNT;++i)if(a==literal_addresses[i])return current->literals[i];
    uint8_t* p=checked(a,0);return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
void bus_write_u32_slow(uint32_t a,uint32_t v) {
#ifdef INIT_IPC_SUPPORT
    if(ipc_port(a)) { ipc_access(a,4,1,v);return; }
#endif
    a=mapped(a,4);uint8_t* p=checked(a,1);++writes;for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(v>>(8*i));
#ifdef INIT_LOADER_SUPPORT
    ++write_epoch;
#endif
}
uint16_t bus_read_u16_slow(uint32_t a) {
#ifdef INIT_IPC_SUPPORT
    if(ipc_port(a)) { ++reads;return (uint16_t)ipc_access(a,2,0,0); }
#endif
#ifdef INIT_POST_SUPPORT
    a=mapped(a,2);if(a%2)forbidden("memory alignment");++reads;
    for(unsigned i=0;i<INIT_REGION_COUNT;++i)if(a>=region_specs[i][0] && (uint64_t)a+2<=(uint64_t)region_specs[i][0]+region_specs[i][1]) {
        uint8_t* p=checked_width(a,2,0);return (uint16_t)(p[0]|((uint16_t)p[1]<<8));
    }
    for(unsigned i=0;i<INIT_LITERAL_COUNT;++i)if((a&~3u)==literal_addresses[i])return (uint16_t)(current->literals[i]>>((a&2u)*8));
    forbidden("memory bounds/readonly");return 0;
#else
    (void)a;forbidden("unsupported memory width");return 0;
#endif
}
uint8_t bus_read_u8_slow(uint32_t a) { (void)a;forbidden("unsupported memory width");return 0; }
void bus_write_u16_slow(uint32_t a,uint16_t v) {
#ifdef INIT_IPC_SUPPORT
    if(ipc_port(a)) { ipc_access(a,2,1,v);return; }
#endif
#ifdef INIT_POST_SUPPORT
    a=mapped(a,2);uint8_t* p=checked_width(a,2,1);++writes;
    p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);++write_epoch;
#else
    (void)a;(void)v;forbidden("unsupported memory width");
#endif
}
void bus_write_u8_slow(uint32_t a,uint8_t v) { (void)a;(void)v;forbidden("unsupported memory width"); }
uint32_t runtime_mem_cycles_slow(uint32_t a,uint32_t width,uint32_t seq) {
    (void)seq;
#ifdef INIT_IPC_SUPPORT
    if(ipc_port(a) && (width==2 || width==4))return 1;
#endif
    a=mapped(a,width);
    if((width!=4
#ifdef INIT_POST_SUPPORT
        && width!=2
#endif
        ) || a%width)forbidden("memory timing address");
    for(unsigned i=0;i<INIT_LITERAL_COUNT;++i)if((a&~3u)==literal_addresses[i])return 1;
    for(unsigned i=0;i<INIT_REGION_COUNT;++i)if(a>=region_specs[i][0] && (uint64_t)a+width<=(uint64_t)region_specs[i][0]+region_specs[i][1])return 1;
    forbidden("memory timing address");return 0;
}
static void queue(uint32_t target) {
    if(queued || g_cpu.R[15]!=target || (g_cpu.cpsr&0xff)!=0xDF)forbidden("invalid transfer state");
    int admitted=0;
    for(unsigned i=0;i<sizeof(admitted_edges)/sizeof(admitted_edges[0]);++i)
        if(admitted_edges[i][0]==
#ifdef INIT_LOADER_SUPPORT
            last_instruction
#else
            active_block
#endif
            && admitted_edges[i][1]==target)admitted=1;
    if(!admitted)forbidden("unknown branch edge");
    pending=target;queued=1;
#ifdef INIT_POST_SUPPORT
    if(target==INIT_STOP) { post_suspended=1;g_nds_unwinding=1; }
#endif
    if(++transfers>INIT_MAX_STEPS)forbidden("transfer budget");
}
void runtime_link_branch(NdsLinkSlot* s) { queue(s->target_pc); }
void runtime_link_fallthrough(NdsLinkSlot* s) { queue(s->target_pc); }
#ifdef INIT_LOADER_SUPPORT
static void invoke_block(void);
static uint32_t mix(uint32_t a,uint32_t b) { return (a^b)*16777619u; }
#ifdef INIT_POST_SUPPORT
static void post_phase_check(int all) {
    if(write_epoch!=visible_epoch)forbidden("unpublished loader memory");
    unsigned count=(unsigned)(sizeof(post_phase_specs)/sizeof(post_phase_specs[0]));
    for(unsigned p=0;p<(all?count:count-1);++p) {
        uint32_t a=post_phase_specs[p][0],n=post_phase_specs[p][1];
        for(uint32_t i=0;i<n;++i) {
            int found=0;
            for(unsigned r=0;r<INIT_REGION_COUNT;++r)if(a+i>=region_specs[r][0] && a+i-region_specs[r][0]<region_specs[r][1]) {
                uint32_t off=a+i-region_specs[r][0];found=1;
                if(!regions[r].initialized[off] || regions[r].bytes[GUARD+off]!=post_phase_expected[p][i])mismatch("publication phase bytes");
                uint32_t line=((a+i)&~31u)-(region_specs[r][0]&~31u);
                if(regions[r].maintenance[line/32]!=3)forbidden("incomplete cache maintenance");
            }
            if(!found)forbidden("phase memory bounds");
        }
    }
}
static int post_transfer_allowed(uint32_t target) {
    for(unsigned i=0;i<sizeof(post_transfers)/sizeof(post_transfers[0]);++i)
        if(post_transfers[i][0]==last_instruction && post_transfers[i][1]==target)return 1;
    return 0;
}
#endif
static void check_loader_event(uint32_t kind,uint32_t target) {
    if(event_index>=LOADER_EVENT_COUNT)mismatch("extra checkpoint");
    const uint32_t* e=loader_events[case_index][event_index];
    if(kind!=e[0] || target!=e[1] || depth!=e[2] || memcmp(g_cpu.R,e+3,sizeof(g_cpu.R)) ||
       g_cpu.cpsr!=e[19] || wrong_checkpoint)mismatch("loader checkpoint CPU state");
    ++event_index;
    if(kind==2 && target==LOADER_CLEAR_ENTRY) {
#ifdef INIT_POST_SUPPORT
        post_phase_check(0);
#else
        if(write_epoch!=visible_epoch)forbidden("unpublished loader memory");
        for(unsigned r=0;r<INIT_REGION_COUNT;++r)if(region_specs[r][0]<0x02000000u || region_specs[r][0]>=0x02400000u) {
            if(memcmp(regions[r].bytes+GUARD,loader_expected[r],region_specs[r][1]))mismatch("loader copy/zero checkpoint");
            unsigned lines=(region_specs[r][1]+(region_specs[r][0]&31u)+31)/32;
            for(unsigned i=0;i<lines;++i)if(regions[r].maintenance[i]!=3)forbidden("incomplete cache maintenance");
        } else {
            for(unsigned i=0;i<region_specs[r][1];++i)
                if(regions[r].bytes[GUARD+i]!=(loader_initial[r]?loader_initial[r][i]:(uint8_t)current->poison))
                    mismatch("main memory changed before clearing");
        }
#endif
    }
}
void runtime_call_push_return(uint32_t p) {
    if(depth>=8)forbidden("call depth");
    int admitted=0;
    for(unsigned i=0;i<sizeof(admitted_calls)/sizeof(admitted_calls[0]);++i)
        if(admitted_calls[i][0]==last_instruction && admitted_calls[i][1]==g_cpu.R[15] && admitted_calls[i][2]==p)admitted=1;
    if(!admitted || g_cpu.R[14]!=p || (g_cpu.cpsr&0xff)!=0xDF)forbidden("unadmitted call frame");
#ifdef INIT_CHECKED_HANDOFF
    handoff_frame_sp[depth]=g_cpu.R[13];
#endif
    frames[depth++]=p;if(depth>maximum_depth)maximum_depth=depth;
}
int runtime_call_should_return(uint32_t p) {
#ifdef INIT_POST_SUPPORT
    int return_site=0;
    for(unsigned i=0;i<sizeof(post_return_sites)/sizeof(post_return_sites[0]);++i)if(post_return_sites[i]==last_instruction)return_site=1;
    if(!return_site) {
        if(post_transfer_allowed(p))return 0;
        forbidden("unadmitted return");
    }
#endif
    if(!depth || p!=frames[depth-1] || g_cpu.R[15]!=p || (g_cpu.cpsr&0xff)!=0xDF)forbidden("unadmitted return");
    --depth;check_loader_event(2,p);return 1;
}
void runtime_link_call(NdsLinkSlot* s) {
    if(!depth || g_cpu.R[15]!=s->target_pc)forbidden("unadmitted call");
    uint32_t caller_block=active_block,caller_pending=pending,caller_queued=queued,caller_insn=last_instruction;
    uint32_t expected_depth=depth-1,continuation=frames[depth-1];
    check_loader_event(1,s->target_pc);pending=s->target_pc;queued=1;
    while(depth>expected_depth) {
        invoke_block();
#ifdef INIT_POST_SUPPORT
        if(post_suspended)return; /* Preserve guest frames; no fabricated return. */
#endif
        if(depth>expected_depth && !queued)forbidden("missing callee transfer");
    }
    if(depth!=expected_depth || queued || g_cpu.R[15]!=continuation || g_nds_unwinding)forbidden("callee return state");
    active_block=caller_block;pending=caller_pending;queued=caller_queued;last_instruction=caller_insn;
}
void runtime_coproc_write(uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2,uint32_t value) {
    if(cp!=15 || op1 || crn!=7 || !((crm==10 && op2==4)||(crm==5 && op2==1)||(crm==14 && op2==1)))forbidden("unsupported processor operation");
    if(crm==10) {
        /* One synchronous CPU, no DMA/devices/host threads: drain publishes all
         * prior backing stores. This explicit contract has no hardware timing. */
        if(!skip_publication)visible_epoch=write_epoch;
    } else {
        uint32_t line=value&~31u;int line_mapped=0;
        line=mapped(line,32);
        for(unsigned i=0;i<INIT_REGION_COUNT;++i)if((region_specs[i][0]<0x02000000u || region_specs[i][0]>=0x02400000u
#ifdef INIT_POST_SUPPORT
            || (region_specs[i][0]<=post_phase_specs[2][0] && (uint64_t)region_specs[i][0]+region_specs[i][1]>=post_phase_specs[2][0]+post_phase_specs[2][1])
#endif
            ) &&
            (uint64_t)line+32>region_specs[i][0] && line<(uint64_t)region_specs[i][0]+region_specs[i][1]) {
            line_mapped=1;
            if(!skip_maintenance)regions[i].maintenance[(line-(region_specs[i][0]&~31u))/32]|=(crm==5?1:2);
        }
        if(!line_mapped)forbidden("unmapped cache line");
        /* TCM and our test backing are coherent/uncached. Cache maintenance
         * records an exact visibility event, not a fabricated device response. */
    }
    ++processor_count;processor_hash=mix(mix(mix(mix(processor_hash,crn),crm),op2),value);
}
uint32_t runtime_coproc_read(uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2) {
    (void)cp;(void)op1;(void)crn;(void)crm;(void)op2;forbidden("unsupported processor read");return 0;
}
void runtime_coproc_cdp(uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2) {
    (void)cp;(void)op1;(void)crn;(void)crm;(void)op2;forbidden("unsupported processor operation");
}
#else
void runtime_link_call(NdsLinkSlot* s) { (void)s;forbidden("unadmitted call"); }
void runtime_call_push_return(uint32_t p) { (void)p;forbidden("unadmitted call frame"); }
int runtime_call_should_return(uint32_t p) { (void)p;forbidden("unadmitted return");return 0; }
#endif
void runtime_call_cancel_return(uint32_t p) { (void)p;forbidden("cancelled return"); }
#ifdef INIT_POST_SUPPORT
void runtime_dispatch(uint32_t p) {
    if(p&3u || !post_transfer_allowed(p))forbidden("unknown dispatch");
    ++indirect_transfers;queue(p);
}
void runtime_dispatch_with_exchange(uint32_t p) {
    if(p&3u)forbidden("unadmitted instruction mode");
    for(unsigned i=0;i<sizeof(admitted_calls)/sizeof(admitted_calls[0]);++i)if(admitted_calls[i][0]==last_instruction && admitted_calls[i][1]==p) {
        NdsLinkSlot slot={0,0,p,0};runtime_link_call(&slot);return;
    }
    if(!post_transfer_allowed(p))forbidden("unknown dispatch");
    check_loader_event(4,p);++indirect_transfers;queue(p);
}
uint32_t runtime_mrs_cpsr(void) { return g_cpu.cpsr; }
uint32_t runtime_mrs_spsr(void) { forbidden("unsupported saved status");return 0; }
void runtime_msr_cpsr(uint32_t value,uint32_t mask) {
    if(mask!=1 || (value&255)!=0xDF)forbidden("status changes masked mode contract");
    g_cpu.cpsr=(g_cpu.cpsr&~255u)|(value&255u);
}
void runtime_msr_spsr(uint32_t value,uint32_t mask) { (void)value;(void)mask;forbidden("unsupported saved status"); }
#else
void runtime_dispatch(uint32_t p) { (void)p;forbidden("unknown dispatch"); }
void runtime_dispatch_with_exchange(uint32_t p) { (void)p;forbidden("interworking"); }
#endif
void runtime_dispatch_miss(uint32_t p) { (void)p;forbidden("dispatch miss"); }
void runtime_dispatch_bad_entry(uint32_t p) { (void)p;forbidden("bad entry"); }
void runtime_tick_slow(uint32_t n) { (void)n;forbidden("cycle budget"); }
bool runtime_should_yield_slow(void) { forbidden("cycle budget");return true; }
bool runtime_slice_yield(void) {
    if(g_insn_count[0]>INIT_MAX_STEPS || g_runtime_cycles>=g_nds_fast_limit)forbidden("slice budget");
    return false; /* Explicit single-CPU, IRQ/FIQ-masked test; no device scheduler. */
}
void runtime_insn_slow(void) {
    if(g_insn_count[0]>INIT_MAX_STEPS || g_insn_count[1])forbidden("instruction budget");
#ifdef INIT_LOADER_SUPPORT
    int found=0;last_instruction=g_cpu.R[15];
#ifdef INIT_POST_SUPPORT
    uint32_t instruction_word=0;
#endif
    for(unsigned i=0;i<sizeof(admitted_words)/sizeof(admitted_words[0]);++i)if(admitted_words[i][0]==last_instruction) {
        found=1;
#ifdef INIT_POST_SUPPORT
        instruction_word=admitted_words[i][1];
#endif
    }
    if(!found)forbidden("unknown instruction address");
    instruction_hash=mix(instruction_hash,last_instruction);
 #ifdef INIT_POST_SUPPORT
    /* Codegen can inline MRS/MSR. Validate/count the admitted guest operation
     * here, before either the inline path or ABI call can change CPU state. */
    if(arm_cond_passes_i(instruction_word>>28)) {
        if((instruction_word&0x0fff0fffu)==0x010f0000u)++status_reads;
        if((instruction_word&0x0ff0fff0u)==0x0120f000u) {
            if(((instruction_word>>16)&15)!=1 || (g_cpu.R[instruction_word&15]&255)!=0xDF)forbidden("status changes masked mode contract");
            ++status_writes;
        }
    }
    if(last_instruction==POST_PUBLISH_PC) { post_phase_check(1);check_loader_event(6,last_instruction); }
#ifdef INIT_IPC_SUPPORT
    if(last_instruction==IPC_PREVIOUS_STOP)check_loader_event(6,last_instruction);
#endif
 #endif
    if(bad_trace)mismatch("instruction path fingerprint");
#else
    uint8_t bytes[68];uint32_t expected[17];
    if(!trace_file || fread(bytes,1,sizeof(bytes),trace_file)!=sizeof(bytes))mismatch("instruction trace length");
    for(unsigned i=0;i<17;++i)expected[i]=bytes[4*i]|((uint32_t)bytes[4*i+1]<<8)|((uint32_t)bytes[4*i+2]<<16)|((uint32_t)bytes[4*i+3]<<24);
    if(bad_trace)expected[0]^=1;
    if(memcmp(g_cpu.R,expected,sizeof(g_cpu.R)) || g_cpu.cpsr!=expected[16])mismatch("instruction CPU trace");
#endif
}
uint32_t runtime_code_cycles(uint32_t p) { (void)p;forbidden("code timing service");return 0; }
uint32_t runtime_mul_cycles(uint32_t operand,uint32_t signed_variant,uint32_t extra) {
    (void)operand;
    if(signed_variant>1 || extra>1)forbidden("multiply timing form");
    /* Explicit test bookkeeping, matching our fixed memory-cost policy.
     * This is not DS multiply timing and supplies no guest-visible result. */
    return 1u+extra;
}
uint32_t arm9_refill_cycles(uint32_t p) {
#ifdef INIT_LOADER_SUPPORT
    for(unsigned i=0;i<sizeof(admitted_calls)/sizeof(admitted_calls[0]);++i)
        if(p==admitted_calls[i][1] || p==admitted_calls[i][2])return 1;
#endif
    for(unsigned i=0;i<sizeof(admitted_edges)/sizeof(admitted_edges[0]);++i)if(admitted_edges[i][1]==p)return 1;
    forbidden("unadmitted refill");return 0;
}
void runtime_unimplemented_op(const char* op,uint32_t p) { (void)op;(void)p;forbidden("unsupported operation"); }
void runtime_live_transfer_slow(uint32_t a,uint32_t b,uint32_t c) { (void)a;(void)b;(void)c;forbidden("live transfer"); }
void runtime_note_code_write_pages(const uint32_t* p,uint32_t n) { (void)p;(void)n;forbidden("fast-window write"); }
void runtime_note_live_write(uint32_t a,uint32_t w,uint32_t old,uint32_t v) { (void)a;(void)w;(void)old;(void)v;forbidden("fast-window write"); }
void runtime_trace_event_slow(uint32_t kind,uint32_t pc,uint32_t a,uint32_t v,uint32_t width) {
    (void)pc;(void)v;
#ifdef INIT_LOADER_SUPPORT
    if(kind==RUNTIME_TRACE_BRANCH && !width && pc==last_instruction) {
        for(unsigned i=0;i<sizeof(admitted_edges)/sizeof(admitted_edges[0]);++i)
            if(admitted_edges[i][0]==pc && admitted_edges[i][1]==a)return;
        forbidden("unknown traced branch");
    }
#endif
    if(kind!=RUNTIME_TRACE_MEM_WRITE || (width!=4
#ifdef INIT_POST_SUPPORT
        && width!=2
#endif
        ))forbidden("trace event");
    /* checked bus validates the actual write; do not initialize here. */
    if(a%width)forbidden("trace alignment");
}
static void no_carry(int c) { if(c)forbidden("flag-changing shift"); }
uint32_t arm_shift_lsl(uint32_t v,uint32_t n,int c) { no_carry(c);return n<32?v<<n:0; }
uint32_t arm_shift_lsr(uint32_t v,uint32_t n,int c) { no_carry(c);return n<32?v>>n:0; }
uint32_t arm_shift_asr(uint32_t v,uint32_t n,int c) { no_carry(c);if(!n)return v;if(n>=32)return v&0x80000000u?UINT32_MAX:0;return (v>>n)|(v&0x80000000u?UINT32_MAX<<(32-n):0); }
uint32_t arm_shift_ror(uint32_t v,uint32_t n,int c) { no_carry(c);n&=31;return n?(v>>n)|(v<<(32-n)):v; }
static void invoke_block(void) {
        if(!queued)forbidden("missing block transfer");
        queued=0;active_block=pending;
        void (*fn)(void)=NULL;
        for(unsigned i=0;i<g_dispatch_native_arm9_init_len;++i)
            if(g_dispatch_native_arm9_init[i].addr==active_block && !g_dispatch_native_arm9_init[i].thumb) {
                if(fn)forbidden("duplicate block");fn=g_dispatch_native_arm9_init[i].fn;
            }
        if(!fn)forbidden("unknown block");
        fn();
}
static void run(void) {
    pending=INIT_ENTRY;queued=1;
    while(pending!=INIT_STOP) {
        invoke_block();
        if(!queued)forbidden("missing block transfer");
    }
    if(!queued || g_cpu.R[15]!=INIT_STOP)forbidden("checkpoint state");
}
int main(int argc,char** argv) {
    const char* control=argc==2?argv[1]:"";
    g_runtime_deep_trace=1;current=&cases[0];
    g_cpu.cpsr=0x100000DF;arm_set_nzc_logic(0,1);
    if(g_cpu.cpsr!=0x700000DF)mismatch("authored logical flags");
    arm_set_nz(0x80000000u);if(g_cpu.cpsr!=0xB00000DF)mismatch("authored NZ preservation");
    /* Authored arithmetic edge checks, including signed overflow and borrow. */
    static const uint32_t flag_checks[][3]={
        {0,0,0x60000000u},{0,1,0x80000000u},{0x80000000u,1,0x30000000u},
        {0x7fffffffu,0xffffffffu,0x90000000u},{0xffffffffu,0,0xa0000000u}
    };
    for(unsigned i=0;i<sizeof(flag_checks)/sizeof(flag_checks[0]);++i) {
        g_cpu.cpsr=0xDF;arm_set_nzcv_sub(flag_checks[i][0],flag_checks[i][1],flag_checks[i][0]-flag_checks[i][1]);
        if(g_cpu.cpsr!=(flag_checks[i][2]|0xDF))mismatch("authored subtraction flags");
    }
    for(unsigned i=0;i<INIT_REGION_COUNT;++i) {
        uint32_t n=region_specs[i][1];
        regions[i].bytes=(uint8_t*)malloc(n+2*GUARD);regions[i].initialized=(uint8_t*)calloc(n,1);
        if(!regions[i].bytes || !regions[i].initialized)forbidden("allocation");
#ifdef INIT_LOADER_SUPPORT
        regions[i].maintenance=(uint8_t*)calloc((n+(region_specs[i][0]&31u)+31)/32,1);
        if(!regions[i].maintenance)forbidden("allocation");
#endif
    }
    if(!strcmp(control,"--unknown-edge")) { g_cpu.R[15]=0;g_cpu.cpsr=0xDF;queue(0); }
    if(!strcmp(control,"--unknown-dispatch"))runtime_dispatch(0);
    if(!strcmp(control,"--bad-return"))runtime_call_should_return(INIT_STOP);
    if(!strcmp(control,"--unadmitted-call")) { NdsLinkSlot s={0};runtime_link_call(&s); }
    if(!strcmp(control,"--readonly-write"))bus_write_u32_slow(literal_addresses[0],0);
    if(!strcmp(control,"--memory-oob"))bus_write_u32_slow(region_specs[0][0]+region_specs[0][1],0);
    if(!strcmp(control,"--memory-unaligned"))bus_write_u32_slow(region_specs[0][0]+1,0);
    if(!strcmp(control,"--uninitialized-read"))bus_read_u32_slow(region_specs[0][0]);
    if(!strcmp(control,"--unsupported"))runtime_unimplemented_op("control",0);
    if(!strcmp(control,"--cycle-budget")) { g_nds_fast_limit=0;runtime_tick(1); }
    if(!strcmp(control,"--instruction-budget")) { g_insn_count[0]=INIT_MAX_STEPS+1;runtime_insn_slow(); }
#ifdef INIT_POST_SUPPORT
    if(!strcmp(control,"--enable-interrupts"))runtime_msr_cpsr(0x5f,1);
    if(!strcmp(control,"--saved-status"))runtime_mrs_spsr();
    if(!strcmp(control,"--thumb-target"))runtime_dispatch_with_exchange(1);
    if(!strcmp(control,"--mirror-boundary"))mapped(0x027fffffu,4);
    if(!strcmp(control,"--unsupported-ipc"))bus_write_u16_slow(
#ifdef INIT_IPC_SUPPORT
        0x04000186u,
#else
        0x04000184u,
#endif
        0);
    if(!strcmp(control,"--halfword-unaligned"))bus_write_u16_slow(region_specs[0][0]+1,0);
    if(!strcmp(control,"--halfword-readonly"))bus_write_u16_slow(literal_addresses[0],0);
#endif
#ifdef INIT_IPC_SUPPORT
    if(!strcmp(control,"--ipc-unknown"))ipc_access(0x04000184u,2,1,0);
    if(!strcmp(control,"--ipc-limit")) { ipc_state=ipc_initial[0];ipc_state.events=ipc_state.event_limit;ipc_access(0x04000184u,2,1,0); }
#endif
#ifdef INIT_LOADER_SUPPORT
    if(!strcmp(control,"--bad-processor"))runtime_coproc_write(15,0,1,0,0,0);
    if(!strcmp(control,"--unmapped-line"))runtime_coproc_write(15,0,7,5,1,0);
    if(!strcmp(control,"--call-depth")) { depth=8;runtime_call_push_return(0); }
    if(!strcmp(control,"--wrong-return-order")) { depth=2;frames[0]=4;frames[1]=8;g_cpu.R[15]=4;runtime_call_should_return(4); }
    wrong_checkpoint=!strcmp(control,"--wrong-checkpoint");skip_publication=!strcmp(control,"--skip-publication");
    skip_maintenance=!strcmp(control,"--skip-maintenance");
#endif
    for(unsigned c=0;c<sizeof(cases)/sizeof(cases[0]);++c) {
        current=&cases[c];memset(&g_cpu,0,sizeof(g_cpu));
        for(unsigned i=0;i<16;++i)g_cpu.R[i]=0x13570000u+i;
#ifdef INIT_POST_SUPPORT
        for(unsigned i=0;i<13;++i)g_cpu.R[i]=(0x13570000u^(current->poison<<16))+i;
#endif
        g_cpu.R[13]=INIT_SP;g_cpu.R[14]=INIT_STOP;g_cpu.R[15]=INIT_ENTRY;g_cpu.cpsr=current->flags;
        ArmCpuState expected=g_cpu;memcpy(expected.R,current->registers,sizeof(expected.R));expected.cpsr=current->final_flags;
        if(!strcmp(control,"--wrong-answer"))expected.R[0]^=1;
        bad_trace=!strcmp(control,"--wrong-trace");
        for(unsigned i=0;i<INIT_REGION_COUNT;++i) {
            memset(regions[i].bytes,0xCD,region_specs[i][1]+2*GUARD);
            memset(regions[i].bytes+GUARD,current->poison,region_specs[i][1]);
            memset(regions[i].initialized,0,region_specs[i][1]);
#ifdef INIT_LOADER_SUPPORT
            memset(regions[i].maintenance,0,(region_specs[i][1]+(region_specs[i][0]&31u)+31)/32);
            if(loader_initial[i]) {
                memcpy(regions[i].bytes+GUARD,loader_initial[i],region_specs[i][1]);
                memcpy(regions[i].initialized,loader_initial_masks[i],region_specs[i][1]);
            }
#endif
        }
#ifdef INIT_LOADER_SUPPORT
        case_index=c;event_index=depth=maximum_depth=write_epoch=visible_epoch=processor_count=0;
        instruction_hash=processor_hash=2166136261u;
#ifdef INIT_POST_SUPPORT
        post_suspended=0;status_reads=status_writes=indirect_transfers=0;
#endif
#else
        trace_file=fopen(current->trace,"rb");if(!trace_file)forbidden("missing expectation trace");
#endif
        reads=writes=transfers=queued=0;g_insn_count[0]=g_insn_count[1]=g_runtime_cycles=0;
#ifdef INIT_IPC_SUPPORT
        ipc_state=ipc_initial[c];ipc_event=0;ipc_wrong_event=!strcmp(control,"--ipc-wrong-event");
#endif
        g_nds_fast_limit=16ull*INIT_MAX_STEPS+1024;g_nds_unwinding=0;g_insn_hook_armed=1;
        g_arm9_code_pub_gen=g_cp15_timing_generation=1;g_arm9_code_class_shift=0;g_arm9_itcm_code_limit=0;
        run();
#ifdef INIT_IPC_SUPPORT
        if(!strcmp(control,"--ipc-corrupt-state"))ipc_state.interrupt_flags[1]^=1;
        if(ipc_event!=ipc_trace_lengths[c] || memcmp(&ipc_state,&ipc_expected[c],sizeof(ipc_state)))mismatch("IPC final state");
#endif
#ifdef INIT_POST_SUPPORT
        if(argc==2 && !strcmp(argv[1],"--corrupt-pending-return") && depth)frames[depth-1]^=4;
        if(argc==2 && !strcmp(argv[1],"--corrupt-stack")) {
            uint32_t sp=mapped(g_cpu.R[13],4);
            for(unsigned i=0;i<INIT_REGION_COUNT;++i)if(sp>=region_specs[i][0] && sp-region_specs[i][0]<region_specs[i][1])regions[i].bytes[GUARD+sp-region_specs[i][0]]^=1;
        }
#endif
#ifdef INIT_LOADER_SUPPORT
        check_loader_event(3,INIT_STOP);
        if(
#ifdef INIT_POST_SUPPORT
           depth!=post_pending_depths[c] || memcmp(frames,post_pending_returns[c],depth*sizeof(uint32_t)) || !post_suspended ||
           status_reads!=post_control_counts[c][0] || status_writes!=post_control_counts[c][1] || indirect_transfers!=post_control_counts[c][2] ||
#else
           depth ||
#endif
           event_index!=LOADER_EVENT_COUNT || instruction_hash!=loader_summaries[c][0] ||
           processor_hash!=loader_summaries[c][1] || processor_count!=loader_summaries[c][2])mismatch("loader execution fingerprint/counts");
#else
        if(fgetc(trace_file)!=EOF || ferror(trace_file))mismatch("instruction trace length");fclose(trace_file);trace_file=NULL;
#endif
        if(!strcmp(control,"--corrupt-canary"))regions[0].bytes[0]^=1;
        if(!strcmp(control,"--corrupt-output"))regions[0].bytes[GUARD]^=1;
        if(memcmp(&expected,&g_cpu,sizeof(expected)))mismatch("final CPU state");
        for(unsigned r=0;r<INIT_REGION_COUNT;++r)for(unsigned i=0;i<region_specs[r][1]+2*GUARD;++i) {
            int guard=i<GUARD || i>=GUARD+region_specs[r][1];
            uint8_t wanted=guard?0xCD:(current->zero_output?0:(uint8_t)current->poison);
#ifdef INIT_LOADER_SUPPORT
            if(!guard)wanted=loader_expected[r][i-GUARD];
#ifdef INIT_IPC_SUPPORT
            if(!guard)wanted=ipc_memory_expected[c][r][i-GUARD];
#endif
#endif
            if(regions[r].bytes[i]!=wanted)mismatch("RAM/canary contents");
            if(!guard && regions[r].initialized[i-GUARD]!=(uint8_t)current->zero_output)mismatch("RAM write coverage");
        }
        if(reads!=current->reads || writes!=current->writes || g_insn_count[0]!=current->instructions || g_insn_count[1] || g_nds_unwinding!=
#ifdef INIT_POST_SUPPORT
            1u
#else
            0u
#endif
            )mismatch("execution counts");
#ifdef INIT_CHECKED_HANDOFF
        IvaliceNativeHandoffRegion handoff_regions[INIT_REGION_COUNT];
        IvaliceNativeHandoff handoff={0};
        handoff.cpu=0;memcpy(handoff.registers,g_cpu.R,sizeof(handoff.registers));
        handoff.cpsr=g_cpu.cpsr;handoff.known=0xffffu;handoff.flags_known=0xf0000000u;
        handoff.depth=depth;handoff.instructions=g_insn_count[0];handoff.ipc=&ipc_state;
        for(unsigned j=0;j<depth;++j) {
            handoff.return_tags[j]=frames[j];handoff.return_sp[j]=handoff_frame_sp[j];handoff.return_modes[j]=31;
        }
        for(unsigned j=0;j<INIT_REGION_COUNT;++j)
            handoff_regions[j]=(IvaliceNativeHandoffRegion){region_specs[j][0],region_specs[j][1],
                regions[j].bytes+GUARD,regions[j].initialized};
        handoff.regions=handoff_regions;handoff.region_count=INIT_REGION_COUNT;
        ivalice_native_handoff(&handoff);
#endif
    }
    for(unsigned i=0;i<INIT_REGION_COUNT;++i) {
        free(regions[i].bytes);free(regions[i].initialized);
#ifdef INIT_LOADER_SUPPORT
#ifdef INIT_POST_SUPPORT
    printf("POST_INIT_PASS pending_frames=%u ",depth);
#endif
        free(regions[i].maintenance);
#endif
    }
#ifdef INIT_LOADER_SUPPORT
    printf("NATIVE_INIT_PASS LOADER_CONNECTED_PASS cases=%u checked_memory=1 strict_returns=1 compact_checkpoints=1 interpreter_linked=0\n",(unsigned)(sizeof(cases)/sizeof(cases[0])));
#else
    printf("NATIVE_INIT_PASS cases=%u checked_memory=1 full_cpu_trace=1 checkpoint=1 interpreter_linked=0\n",(unsigned)(sizeof(cases)/sizeof(cases[0])));
#endif
    return 0;
}
