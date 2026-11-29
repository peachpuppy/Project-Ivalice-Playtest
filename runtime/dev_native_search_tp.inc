/* Native-mode table search (ARM9 0x020B1888) and touch-panel busy-wait
 * (ARM9 0x0200DFF0). Included once by ivalice_dev_boot.c, before the block
 * runner, so that it can use the runtime's memory map, halt and IRQ state.
 * Both are opt-in and off by default; see
 * docs/DEV_LOG_NATIVE_SEARCH_TP_20261123.md.
 *
 * IVALICE_DEV_NATIVE_SEARCH=1      the routine's result is computed natively
 *                                  at its entry and ARM9 jumps to the return
 *                                  address, charged one ARM9 cycle per guest
 *                                  instruction the routine would retire.
 * IVALICE_DEV_NATIVE_SEARCH=shadow nothing changes: each call is predicted at
 *                                  entry and compared when the guest returns.
 * IVALICE_DEV_NATIVE_TPWAIT=1      at the wait-loop head, while a requested bit
 *                                  is set and the IPC receive IRQ can be
 *                                  delivered, ARM9 halts until the next IRQ
 *                                  (as SVC Halt does) and then re-checks.
 * IVALICE_DEV_NATIVE_TPWAIT=shadow nothing changes: each wait's decision, IRQs
 *                                  and exit registers are logged. */
#include "dev_native_search.h"
#include "dev_native_tpwait.h"
enum {NS_CODE=DEV_NATIVE_SEARCH_CHECKS,NS_SCHEDULER,NS_REASONS};
static unsigned native_search_mode,native_tp_mode; /* 0 off, 1 shadow, 2 native */
static uint8_t ns_code[4*DEV_NATIVE_SEARCH_WORDS],ntp_code[4*DEV_NATIVE_TPWAIT_WORDS];
static unsigned long long ns_calls,ns_native,ns_found,ns_entries,ns_instructions,ns_fallbacks[NS_REASONS];
static unsigned long long ns_predicted,ns_match,ns_mismatch,ns_nested,ns_abandoned,ns_irq_during;
static unsigned long long ns_cycles_equal,ns_cycles_differ,ns_steps_equal,ns_reference_cycles,ns_declared_cycles;
static struct {
    unsigned pending,thumb,depth;uint32_t r[16],cpsr,pc,sp,list,key;
    unsigned long long irq,steps,instructions;uint64_t cycles;
} ns_shadow;
static unsigned long long ntp_calls,ntp_code_fallbacks,ntp_decisions[DEV_NATIVE_TPWAIT_DECISIONS],ntp_halts,ntp_waits;
static unsigned long long ntp_exit_ok,ntp_exit_bad,ntp_irqs,ntp_irq_max,ntp_halt_waits_without_irq,ntp_wait_steps,ntp_wait_ticks,ntp_abandoned;
static struct {
    unsigned pending,evaluated,decision,depth;uint32_t r0,sp;unsigned long long irq,steps;uint64_t cycles;
} ntp;
static void native_words_bytes(uint8_t* bytes,const uint32_t* words,unsigned count){
    for(unsigned i=0;i<4u*count;++i)bytes[i]=(uint8_t)(words[i/4u]>>(8u*(i%4u)));
}
/* An aligned 2/4-byte ARM9 read that is proven to be plain RAM or TCM: the same
 * resolution as read_bus_core's memory fast path, without any device. */
static int native_plain_read(void* context,uint32_t a,unsigned n,uint32_t* value){
    (void)context;
    if((n!=2 && n!=4) || (a&(n-1u)) || a>=0x04000000u)return 0;
    size_t span=0;const uint8_t* data=dma_bus?NULL:dev_cp15_resolve(&cp15,0,a,DEV_DATA_READ,&span);
    if(data){if(span<n)return 0;}
    else data=locate(0,a,n,DEV_R);
    if(!data)return 0;
    uint32_t v=0;for(unsigned i=0;i<n;++i)v|=(uint32_t)data[i]<<(8*i);
    *value=v;return 1;
}
static int native_search_check(DevNativeSearchPlan* plan){
    if(!profile->cycle_scheduler){++ns_fallbacks[NS_SCHEDULER];return 0;}
    if(!valid_bytes(0,DEV_NATIVE_SEARCH_ENTRY,sizeof(ns_code),ns_code)){++ns_fallbacks[NS_CODE];return 0;}
    DevNativeSearchCheck check=dev_native_search_plan(g_cpu.R,native_plain_read,NULL,plan);
    if(check!=DEV_NATIVE_SEARCH_OK){++ns_fallbacks[check];return 0;}
    return 1;
}
static void ns_mismatch_at(const char* field,unsigned index,uint32_t want,uint32_t got){
    if(++ns_mismatch<=8)fprintf(stderr,"DEV_NATIVE_SEARCH_MISMATCH call=%llu field=%s index=%u want=%08x got=%08x list=%08x key=%08x\n",
        ns_predicted,field,index,want,got,ns_shadow.list,ns_shadow.key);
}
/* At DEV_NATIVE_SEARCH_ENTRY (ARM9, ARM state). Returns 1 when native mode
 * replaced the call (the turn then ends as DEV_CPU_PATH_NATIVE, whose value is
 * 0), otherwise 0 (the guest routine runs). */
static int native_search_entry(void){
    ++ns_calls;
    DevNativeSearchPlan plan;
    if(native_search_mode==2){
        if(!native_search_check(&plan))return 0;
        require(cycles[0]<=UINT64_MAX-plan.instructions,"CPU cycle clock overflow");
        dev_native_search_apply(g_cpu.R,&g_cpu.cpsr,&plan);
        cycles[0]+=plan.instructions;contexts[0]=g_cpu;
        ++ns_native;ns_found+=plan.found;ns_entries+=plan.found?plan.index+1u:plan.count;ns_instructions+=plan.instructions;
        return 1;
    }
    if(ns_shadow.pending){
        if(irq_depth[0]!=ns_shadow.depth){++ns_nested;return 0;}  /* a call from an IRQ handler inside a watched call */
        ++ns_abandoned;ns_shadow.pending=0;                       /* the watched call never returned */
    }
    if(!native_search_check(&plan))return 0;
    ns_shadow.list=g_cpu.R[0];ns_shadow.key=g_cpu.R[1];
    memcpy(ns_shadow.r,g_cpu.R,sizeof(ns_shadow.r));ns_shadow.cpsr=g_cpu.cpsr;
    dev_native_search_apply(ns_shadow.r,&ns_shadow.cpsr,&plan);
    ns_shadow.pc=ns_shadow.r[15];ns_shadow.thumb=(ns_shadow.cpsr>>5)&1u;ns_shadow.sp=g_cpu.R[13];ns_shadow.depth=irq_depth[0];
    ns_shadow.irq=irq_entries[0];ns_shadow.steps=steps;ns_shadow.cycles=cycles[0];ns_shadow.instructions=plan.instructions;
    ns_shadow.pending=1;++ns_predicted;
    return 0;
}
/* Shadow: the guest is back at the predicted return address, same stack and
 * IRQ depth. Registers r4-r11 are untouched by the routine; an IRQ taken here
 * first has already returned (its wrapper restores r0-r3, r12, lr and CPSR). */
static void native_search_return(void){
    ns_shadow.pending=0;
    const char* bad=NULL;unsigned index=0;uint32_t want=0,got=0;
    for(unsigned i=0;i<16 && !bad;++i)if(g_cpu.R[i]!=ns_shadow.r[i]){bad="register";index=i;want=ns_shadow.r[i];got=g_cpu.R[i];}
    if(!bad && g_cpu.cpsr!=ns_shadow.cpsr){bad="cpsr";want=ns_shadow.cpsr;got=g_cpu.cpsr;}
    if(bad)ns_mismatch_at(bad,index,want,got);else ++ns_match;
    if(irq_entries[0]!=ns_shadow.irq){++ns_irq_during;return;}
    const uint64_t spent=cycles[0]-ns_shadow.cycles;
    ns_reference_cycles+=spent;ns_declared_cycles+=ns_shadow.instructions;
    if(spent==ns_shadow.instructions)++ns_cycles_equal;else ++ns_cycles_differ;
    if(steps-ns_shadow.steps==ns_shadow.instructions)++ns_steps_equal;
}
/* At the wait routine's entry, loop head and exit (ARM9, ARM state). */
static void native_tp_enter(void){
    ++ntp_calls;
    if(ntp.pending){++ntp_abandoned;ntp.pending=0;}
    if(!valid_bytes(0,DEV_NATIVE_TPWAIT_ENTRY,sizeof(ntp_code),ntp_code)){++ntp_code_fallbacks;return;}
    ntp.pending=1;ntp.evaluated=0;ntp.decision=0;ntp.depth=irq_depth[0];ntp.r0=g_cpu.R[0];ntp.sp=g_cpu.R[13];
    ntp.irq=irq_entries[0];ntp.steps=steps;ntp.cycles=cycles[0];
}
/* Returns 1 when ARM9 was halted (the turn ends as DEV_CPU_PATH_HALT). */
static int native_tp_loop(void){
    if(!ntp.pending || irq_depth[0]!=ntp.depth || (ntp.evaluated && native_tp_mode!=2))return 0;
    uint32_t flags=0;DevNativeTpWaitDecision d;
    if(g_cpu.R[1]!=DEV_NATIVE_TPWAIT_STATE || !native_plain_read(NULL,DEV_NATIVE_TPWAIT_STATE+DEV_NATIVE_TPWAIT_FLAG_OFFSET,2,&flags))d=DEV_NATIVE_TPWAIT_REGISTERS;
    else d=dev_native_tpwait_decide(g_cpu.R,g_cpu.cpsr,flags,ipc.master_enable[0],ipc.interrupt_enable[0]);
    if(!ntp.evaluated){ntp.evaluated=1;ntp.decision=d;++ntp_decisions[d];}
    if(native_tp_mode==2 && d==DEV_NATIVE_TPWAIT_HALT && profile->cycle_scheduler){
        /* Nothing is pending (an IRQ would have been entered above), so the
         * ordinary halted turns idle until IE&IF with IME, then take the IRQ;
         * its handler returns here and the next turn decides again. */
        halt_cpu();contexts[0]=g_cpu;++ntp_halts;return 1;
    }
    return 0;
}
static void native_tp_exit(void){
    if(!ntp.pending || irq_depth[0]!=ntp.depth || g_cpu.R[13]!=ntp.sp)return;
    ntp.pending=0;++ntp_waits;
    if(dev_native_tpwait_exit_ok(ntp.r0,ntp.sp,g_cpu.R,g_cpu.cpsr))++ntp_exit_ok;
    else if(++ntp_exit_bad<=8)fprintf(stderr,"DEV_NATIVE_TPWAIT_EXIT_BAD wait=%llu r0=%08x r1=%08x r2=%08x cpsr=%08x\n",ntp_waits,g_cpu.R[0],g_cpu.R[1],g_cpu.R[2],g_cpu.cpsr);
    const unsigned long long irqs=irq_entries[0]-ntp.irq;
    ntp_irqs+=irqs;if(irqs>ntp_irq_max)ntp_irq_max=irqs;
    if(ntp.evaluated && ntp.decision==DEV_NATIVE_TPWAIT_HALT && !irqs)++ntp_halt_waits_without_irq;
    ntp_wait_steps+=steps-ntp.steps;ntp_wait_ticks+=(cycles[0]-ntp.cycles)/2u;
}
/* Every ARM9 turn after the IRQ-entry check, while either mode is on. Returns 1
 * when the turn is finished and stores its path; DEV_CPU_PATH_NATIVE is 0, so
 * the path value itself cannot double as the "handled" flag. */
static int native_search_tp_turn(uint32_t pc,unsigned thumb,unsigned* path){
    if(native_search_mode){
        if(ns_shadow.pending && pc==ns_shadow.pc && thumb==ns_shadow.thumb && irq_depth[0]==ns_shadow.depth && g_cpu.R[13]==ns_shadow.sp)native_search_return();
        if(pc==DEV_NATIVE_SEARCH_ENTRY && !thumb && native_search_entry()){*path=DEV_CPU_PATH_NATIVE;return 1;}
    }
    if(native_tp_mode && !thumb){
        if(pc==DEV_NATIVE_TPWAIT_ENTRY)native_tp_enter();
        else if(pc==DEV_NATIVE_TPWAIT_LOOP){if(native_tp_loop()){*path=DEV_CPU_PATH_HALT;return 1;}}
        else if(pc==DEV_NATIVE_TPWAIT_EXIT)native_tp_exit();
    }
    return 0;
}
/* Inline pre-filter for run_one_body, so that ordinary ARM9 turns pay two
 * compares instead of a call: true only at a watched address or while a shadow
 * search return is pending. */
#define NATIVE_SEARCH_TP_GATE(pc) ((pc)==DEV_NATIVE_SEARCH_ENTRY || ns_shadow.pending || \
    (uint32_t)((pc)-DEV_NATIVE_TPWAIT_ENTRY)<=DEV_NATIVE_TPWAIT_EXIT-DEV_NATIVE_TPWAIT_ENTRY)
/* The block runner must hand these addresses back to an ordinary turn. */
static int native_search_tp_watch(uint32_t pc,unsigned thumb){
    if(native_search_mode && ((pc==DEV_NATIVE_SEARCH_ENTRY && !thumb) || (ns_shadow.pending && pc==ns_shadow.pc)))return 1;
    return native_tp_mode && !thumb && (pc==DEV_NATIVE_TPWAIT_ENTRY || pc==DEV_NATIVE_TPWAIT_LOOP || pc==DEV_NATIVE_TPWAIT_EXIT);
}
static unsigned native_mode_option(const char* name){
    const char* option=getenv(name);
    unsigned mode=!option || !*option?0u:!strcmp(option,"shadow")?1u:!strcmp(option,"1")?2u:3u;
    if(mode==3){fprintf(stderr,"%s must be shadow or 1\n",name);dev_fail("invalid native-mode option");}
    return mode;
}
static void native_search_tp_init(void){
    native_search_mode=native_mode_option("IVALICE_DEV_NATIVE_SEARCH");
    native_tp_mode=native_mode_option("IVALICE_DEV_NATIVE_TPWAIT");
    native_words_bytes(ns_code,dev_native_search_words,DEV_NATIVE_SEARCH_WORDS);
    native_words_bytes(ntp_code,dev_native_tpwait_words,DEV_NATIVE_TPWAIT_WORDS);
    ns_calls=ns_native=ns_found=ns_entries=ns_instructions=0;memset(ns_fallbacks,0,sizeof(ns_fallbacks));
    ns_predicted=ns_match=ns_mismatch=ns_nested=ns_abandoned=ns_irq_during=0;
    ns_cycles_equal=ns_cycles_differ=ns_steps_equal=ns_reference_cycles=ns_declared_cycles=0;memset(&ns_shadow,0,sizeof(ns_shadow));
    ntp_calls=ntp_code_fallbacks=ntp_halts=ntp_waits=0;memset(ntp_decisions,0,sizeof(ntp_decisions));
    ntp_exit_ok=ntp_exit_bad=ntp_irqs=ntp_irq_max=ntp_halt_waits_without_irq=ntp_wait_steps=ntp_wait_ticks=ntp_abandoned=0;memset(&ntp,0,sizeof(ntp));
    if(native_search_mode || native_tp_mode)fprintf(stderr,"DEV_NATIVE_SEARCH_TP requested search=%s tpwait=%s\n",
        native_search_mode==2?"native":native_search_mode?"shadow":"off",native_tp_mode==2?"native":native_tp_mode?"shadow":"off");
}
static void native_search_tp_report(void){
    static const char* modes[3]={"off","shadow","native"};
    if(native_search_mode)fprintf(stderr,"DEV_NATIVE_SEARCH mode=%s calls=%llu native=%llu found=%llu entries=%llu skipped_instructions=%llu "
        "fallbacks=count:%llu,memory:%llu,code:%llu,scheduler:%llu shadow_predicted=%llu shadow_match=%llu shadow_mismatch=%llu "
        "shadow_irq_during=%llu shadow_nested=%llu shadow_abandoned=%llu shadow_pending=%u cycles_equal=%llu cycles_differ=%llu "
        "steps_equal=%llu reference_cycles=%llu declared_cycles=%llu\n",
        modes[native_search_mode],ns_calls,ns_native,ns_found,ns_entries,ns_instructions,
        ns_fallbacks[DEV_NATIVE_SEARCH_COUNT],ns_fallbacks[DEV_NATIVE_SEARCH_MEMORY],ns_fallbacks[NS_CODE],ns_fallbacks[NS_SCHEDULER],
        ns_predicted,ns_match,ns_mismatch,ns_irq_during,ns_nested,ns_abandoned,ns_shadow.pending,ns_cycles_equal,ns_cycles_differ,
        ns_steps_equal,ns_reference_cycles,ns_declared_cycles);
    if(native_tp_mode)fprintf(stderr,"DEV_NATIVE_TPWAIT mode=%s calls=%llu waits=%llu code_fallbacks=%llu "
        "decisions=clear:%llu,halt:%llu,registers:%llu,irq_masked:%llu,ime_off:%llu,no_fifo_irq:%llu halts=%llu exit_ok=%llu exit_bad=%llu "
        "irqs=%llu irq_max=%llu halt_waits_without_irq=%llu wait_instructions=%llu wait_ticks=%llu abandoned=%llu pending=%u\n",
        modes[native_tp_mode],ntp_calls,ntp_waits,ntp_code_fallbacks,
        ntp_decisions[DEV_NATIVE_TPWAIT_CLEAR],ntp_decisions[DEV_NATIVE_TPWAIT_HALT],ntp_decisions[DEV_NATIVE_TPWAIT_REGISTERS],
        ntp_decisions[DEV_NATIVE_TPWAIT_IRQ_MASKED],ntp_decisions[DEV_NATIVE_TPWAIT_IME_OFF],ntp_decisions[DEV_NATIVE_TPWAIT_NO_FIFO_IRQ],
        ntp_halts,ntp_exit_ok,ntp_exit_bad,ntp_irqs,ntp_irq_max,ntp_halt_waits_without_irq,ntp_wait_steps,ntp_wait_ticks,ntp_abandoned,ntp.pending);
}
