/* Project-owned bounded checked-memory harness. No interpreter or DS runner. */
#include "runtime_arm.h"
#include "probe_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "abi_globals.inc"
#define SOURCE_ADDRESS 0x02300000u
#define DEST_ADDRESS 0x02301000u
#define GUARD 16u
static uint8_t source[128+2*GUARD],destination[128+2*GUARD];
static unsigned reads,writes;
typedef struct CopyCase { uint8_t input[128]; uint32_t flags,registers[16]; } CopyCase;
static const CopyCase cases[]={
#include "copy_cases.inc"
};
static void forbidden(const char* message) { fprintf(stderr,"FORBIDDEN_SERVICE: %s\n",message);exit(86); }
static uint8_t* checked(uint32_t address,uint32_t width,int write) {
    uint32_t base=write?DEST_ADDRESS:SOURCE_ADDRESS;
    if ((width!=1 && width!=2 && width!=4) || address%width ||
        address<base || (uint64_t)(address-base)+width>PROBE_COPY_BYTES) forbidden(write?"invalid write":"invalid read");
    if (!g_runtime_deep_trace) forbidden("unchecked bus policy");
    return (write?destination:source)+GUARD+(address-base);
}
uint32_t bus_read_u32_slow(uint32_t a) { uint8_t* p=checked(a,4,0);++reads;return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
uint16_t bus_read_u16_slow(uint32_t a) { uint8_t* p=checked(a,2,0);++reads;return (uint16_t)(p[0]|((uint32_t)p[1]<<8)); }
uint8_t bus_read_u8_slow(uint32_t a) { ++reads;return *checked(a,1,0); }
void bus_write_u32_slow(uint32_t a,uint32_t v) { uint8_t* p=checked(a,4,1);++writes;for(unsigned i=0;i<4;++i)p[i]=(uint8_t)(v>>(8*i)); }
void bus_write_u16_slow(uint32_t a,uint16_t v) { uint8_t* p=checked(a,2,1);++writes;p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8); }
void bus_write_u8_slow(uint32_t a,uint8_t v) { ++writes;*checked(a,1,1)=v; }
/* NDS_PROFILE_MEM_TIMING routes every access here: checked bookkeeping only. */
uint32_t runtime_mem_cycles_slow(uint32_t a,uint32_t width,uint32_t sequential) {
    (void)sequential;
    if (a>=SOURCE_ADDRESS && a<SOURCE_ADDRESS+PROBE_COPY_BYTES) checked(a,width,0);
    else checked(a,width,1);
    return 1u;
}
uint32_t arm9_refill_cycles(uint32_t pc) { if(pc!=PROBE_RETURN_PC)forbidden("unexpected return PC");return 1u; }
int runtime_call_should_return(uint32_t pc) { if(pc!=PROBE_RETURN_PC)forbidden("unexpected return PC");return 1; }
void runtime_tick_slow(uint32_t c) { (void)c;forbidden("execution budget"); }
bool runtime_should_yield_slow(void) { forbidden("execution budget");return true; }
uint32_t runtime_code_cycles(uint32_t pc) { (void)pc;forbidden("code timing");return 0; }
void runtime_insn_slow(void) { forbidden("trace hook"); }
void runtime_dispatch(uint32_t pc) { (void)pc;forbidden("unknown dispatch"); }
void runtime_dispatch_with_exchange(uint32_t pc) { (void)pc;forbidden("unknown dispatch"); }
void runtime_dispatch_miss(uint32_t pc) { (void)pc;forbidden("dispatch miss"); }
void runtime_dispatch_bad_entry(uint32_t pc) { (void)pc;forbidden("bad entry"); }
void runtime_link_fallthrough(NdsLinkSlot* s) { (void)s;forbidden("fallthrough"); }
void runtime_live_transfer_slow(uint32_t a,uint32_t b,uint32_t c) { (void)a;(void)b;(void)c;forbidden("transfer hook"); }
void runtime_unimplemented_op(const char* op,uint32_t pc) { (void)op;(void)pc;forbidden("unimplemented op"); }
void runtime_note_code_write_pages(const uint32_t* p,uint32_t n) { (void)p;(void)n;forbidden("unexpected fast-window write"); }
void runtime_note_live_write(uint32_t a,uint32_t w,uint32_t old,uint32_t value) { (void)a;(void)w;(void)old;(void)value;forbidden("unexpected fast-window write"); }
/* Diagnostic trace is permitted for the known finite sequence of stores only;
 * trace does not perform or replace a memory access. */
void runtime_trace_event_slow(uint32_t kind,uint32_t pc,uint32_t a,uint32_t v,uint32_t width) {
    (void)pc;(void)v;
    if(kind!=RUNTIME_TRACE_MEM_WRITE)forbidden("unexpected trace event");
    checked(a,width,1);
}
int main(int argc,char** argv) {
    g_runtime_deep_trace=1;
    if(argc==2) {
        if(!strcmp(argv[1],"--read-oob"))bus_read_u32_slow(SOURCE_ADDRESS+PROBE_COPY_BYTES);
        if(!strcmp(argv[1],"--write-oob"))bus_write_u32_slow(DEST_ADDRESS+PROBE_COPY_BYTES,0);
        if(!strcmp(argv[1],"--source-write"))bus_write_u32_slow(SOURCE_ADDRESS,0);
        if(!strcmp(argv[1],"--unknown-dispatch"))runtime_dispatch(0);
        if(!strcmp(argv[1],"--bad-return"))arm9_refill_cycles(0);
        if(!strcmp(argv[1],"--budget")) { g_nds_fast_limit=0;runtime_tick(1); }
    }
    void (*entry)(void)=NULL;
    for(unsigned i=0;i<PROBE_DISPATCH_LEN;++i)if(PROBE_DISPATCH[i].addr==PROBE_ENTRY && !PROBE_DISPATCH[i].thumb)entry=PROBE_DISPATCH[i].fn;
    if(!entry)return 3;
    for(unsigned c=0;c<sizeof(cases)/sizeof(cases[0]);++c) {
        memset(&g_cpu,0,sizeof(g_cpu));
        for(unsigned r=0;r<16;++r)g_cpu.R[r]=0x13570000u+r;
        g_cpu.R[PROBE_SOURCE_REG]=SOURCE_ADDRESS;g_cpu.R[PROBE_DEST_REG]=DEST_ADDRESS;
        g_cpu.R[14]=PROBE_RETURN_PC;g_cpu.R[15]=PROBE_ENTRY;g_cpu.cpsr=cases[c].flags|0x1fu;
        ArmCpuState expected=g_cpu;
        for(unsigned r=0;r<16;++r)expected.R[r]=cases[c].registers[r];
        expected.R[15]=PROBE_RETURN_PC;
        memset(source,0xCD,sizeof(source));memset(destination,0xA5,sizeof(destination));
        memcpy(source+GUARD,cases[c].input,128);
        uint8_t expected_source[sizeof(source)],expected_dest[sizeof(destination)];
        memcpy(expected_source,source,sizeof(source));memcpy(expected_dest,destination,sizeof(destination));
        /* Independent high-level oracle: copy the declared complete byte range. */
        memcpy(expected_dest+GUARD,cases[c].input,PROBE_COPY_BYTES);
        if(argc==2 && !strcmp(argv[1],"--wrong-answer"))expected_dest[GUARD]^=1;
        reads=writes=0;g_insn_count[0]=g_insn_count[1]=0;
        g_runtime_cycles=0;g_nds_fast_limit=4096;g_nds_unwinding=0;
        g_arm9_code_pub_gen=g_cp15_timing_generation=1;g_arm9_code_class_shift=0;g_arm9_itcm_code_limit=0;
        entry();
        if(memcmp(&expected,&g_cpu,sizeof(expected)) || memcmp(source,expected_source,sizeof(source)) ||
           memcmp(destination,expected_dest,sizeof(destination)) || reads!=PROBE_READS || writes!=PROBE_WRITES ||
           g_insn_count[0]!=PROBE_INSTRUCTIONS || g_insn_count[1] || g_nds_unwinding) {
            fprintf(stderr,"RESULT_MISMATCH case=%u cpu=%d src=%d dst=%d reads=%u writes=%u instructions=%llu\n",c,
              memcmp(&expected,&g_cpu,sizeof(expected))!=0,memcmp(source,expected_source,sizeof(source))!=0,
              memcmp(destination,expected_dest,sizeof(destination))!=0,reads,writes,g_insn_count[0]);return 2;
        }
    }
    printf("NATIVE_MEMORY_PASS cases=%u instructions=%u copy_bytes=%u checked_memory=1 interpreter_linked=0\n",
       (unsigned)(sizeof(cases)/sizeof(cases[0])),PROBE_INSTRUCTIONS,PROBE_COPY_BYTES);
    return 0;
}
