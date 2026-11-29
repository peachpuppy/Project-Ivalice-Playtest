/* Native-mode IMA-ADPCM block decoder at ARM9 0x02020080
 * (docs/DEV_LOG_NATIVE_ADPCM_20261124.md; logic in dev_native_adpcm.c).
 * Included once by ivalice_dev_boot.c after the MI block; uses its globals.
 * IVALICE_DEV_NATIVE_ADPCM=1: at the routine entry, when the 50 code words
 * match and every range the call touches is plain memory (view()), the whole
 * call runs in one ARM9 turn. Every guest load and store goes through
 * read_bus/write_bus in the loop's own order and width; registers and flags
 * are exact; execution continues at the popped return address; ARM9 is charged
 * the declared cost. Changed timing only: no guest instructions retire for the
 * call, its accesses happen at one instant, no IRQ or DMA runs in the middle.
 * =shadow changes nothing: it predicts each call at entry into a private
 * overlay and compares memory, registers and flags when the guest returns. */
enum {NA_CODE=DEV_NATIVE_ADPCM_CHECKS,NA_DMA,NA_REGION,NA_NESTED,NA_REASONS};
static unsigned native_adpcm_mode; /* 0 off, 1 shadow, 2 native */
static unsigned long long na_calls,na_done,na_samples,na_cycles,na_guest,na_fallbacks[NA_REASONS],
    na_match,na_mismatch,na_interrupted,na_abandoned;
static struct {unsigned pending,thumb,mode,depth;uint32_t r[16],cpsr,sp;unsigned long long irq;DevNativeAdpcmShadow overlay;} na_shadow;
/* The code words as little-endian bytes, compared with the selector's own
 * byte checker (contiguous host spans, same mapping rules as instruction fetch). */
static uint8_t na_code_bytes[4u*DEV_NATIVE_ADPCM_WORDS];static unsigned na_code_ready;
static int native_adpcm_code(void){
    if(!na_code_ready){
        for(unsigned i=0;i<DEV_NATIVE_ADPCM_WORDS;++i)
            for(unsigned j=0;j<4;++j)na_code_bytes[4u*i+j]=(uint8_t)(dev_native_adpcm_code[i]>>(8*j));
        na_code_ready=1;
    }
    return valid_bytes(0,DEV_NATIVE_ADPCM_ENTRY,sizeof(na_code_bytes),na_code_bytes);
}
static int native_adpcm_plain(uint32_t a,uint32_t n,DevAccess access){
    for(uint64_t p=a,end=(uint64_t)a+n;p<end;p=(p|0xfffu)+1u)if(!view(0,(uint32_t)p,access))return 0;
    return 1;
}
static uint32_t native_adpcm_read(void* context,uint32_t a,unsigned n){(void)context;return read_bus(a,n);}
static void native_adpcm_write(void* context,uint32_t a,uint32_t v,unsigned n){(void)context;write_bus(a,v,n);}
static int native_adpcm_check(DevNativeAdpcmPlan* plan){
    if(!native_adpcm_code()){++na_fallbacks[NA_CODE];return 0;}
    /* The plan reads the literal pool and the state's index: check those first. */
    if(!native_adpcm_plain(DEV_NATIVE_ADPCM_LITERALS,12u,DEV_DATA_READ) || (g_cpu.R[3]&3u) ||
       !native_adpcm_plain(g_cpu.R[3],8u,DEV_DATA_WRITE)){++na_fallbacks[NA_REGION];return 0;}
    const DevNativeAdpcmBus bus={NULL,native_adpcm_read,native_adpcm_write};
    const DevNativeAdpcmCheck check=dev_native_adpcm_plan(g_cpu.R,&bus,plan);
    if(check!=DEV_NATIVE_ADPCM_OK){++na_fallbacks[check];return 0;}
    if(dma.running_channels){++na_fallbacks[NA_DMA];return 0;}
    if(!native_adpcm_plain(plan->source,plan->source_bytes,DEV_DATA_READ) ||
       !native_adpcm_plain(plan->destination,plan->destination_bytes,DEV_DATA_WRITE) ||
       !native_adpcm_plain(plan->stack,40u,DEV_DATA_WRITE) ||
       !native_adpcm_plain(plan->step_table,4u*(DEV_NATIVE_ADPCM_MAX_INDEX+1u),DEV_DATA_READ) ||
       !native_adpcm_plain(plan->index_table,64u,DEV_DATA_READ)){++na_fallbacks[NA_REGION];return 0;}
    return 1;
}
static int native_adpcm_peek(void* context,uint32_t a,uint8_t* v){
    (void)context;const uint8_t* b=view(0,a,DEV_DATA_READ);if(!b)return 0;*v=*b;return 1;
}
static void native_adpcm_compare(void){
    const char* bad=NULL;uint32_t where=0;
    if(na_shadow.overlay.failed)bad="peek";
    else if(!dev_native_adpcm_shadow_compare(&na_shadow.overlay,&where))bad="memory";
    for(unsigned i=0;i<16 && !bad;++i)if(g_cpu.R[i]!=na_shadow.r[i]){bad="registers";where=i;}
    if(!bad && (g_cpu.cpsr>>28)!=(na_shadow.cpsr>>28))bad="flags";
    const unsigned interrupted=irq_entries[0]!=na_shadow.irq;na_interrupted+=interrupted;
    if(!bad)++na_match;
    else if(++na_mismatch<=8)fprintf(stderr,"DEV_NATIVE_ADPCM_MISMATCH call=%llu field=%s at=%08x interrupted=%u\n",
        na_match+na_mismatch,bad,where,interrupted);
    dev_native_adpcm_shadow_end(&na_shadow.overlay);na_shadow.pending=0;
}
/* ---- =exact: the routine's own instructions in C, same clock, slice-bounded ---- */
static unsigned long long na_exact_entries,na_exact_instructions,na_exact_stops[5],na_exact_refused;
static uint32_t na_code_cycles(void* c,uint32_t pc){(void)c;return nds_code_numc(pc,NDS_ARM9_CODE_K(pc,0));}
static uint32_t na_mem_cycles(void* c,uint32_t a,uint32_t width,uint32_t seq){(void)c;return runtime_mem_cycles(a,width,seq);}
static uint32_t na_refill(void* c,uint32_t target){(void)c;return arm9_refill_cycles(target);}
static uint32_t na_combine(uint32_t code,uint32_t data,uint32_t internal,uint32_t has_data){return arm9_cycle_combine(code,data,internal,has_data);}
/* Every range the remaining instructions can touch, from the current registers, conservatively. */
static int native_adpcm_exact_ranges(void){
    const uint32_t* r=g_cpu.R;const int32_t left=(int32_t)r[2];const uint32_t n=left>0?(uint32_t)left:0u;
    if(n>DEV_NATIVE_ADPCM_MAX_SAMPLES || (r[13]&3u) || (r[3]&3u) || (r[1]&1u) || r[13]<40u)return 0;
    if(!native_adpcm_plain(DEV_NATIVE_ADPCM_LITERALS,12u,DEV_DATA_READ))return 0;
    const uint32_t step=read_bus(DEV_NATIVE_ADPCM_LITERALS,4),index=read_bus(DEV_NATIVE_ADPCM_LITERALS+4u,4);
    if((step&3u) || (index&3u))return 0;
    return native_adpcm_plain(r[0],n/2u+2u,DEV_DATA_READ) && native_adpcm_plain(r[1],2u*n+2u,DEV_DATA_WRITE) &&
           native_adpcm_plain(r[13]-40u,80u,DEV_DATA_WRITE) && native_adpcm_plain(r[3],8u,DEV_DATA_WRITE) &&
           native_adpcm_plain(step,4u*(DEV_NATIVE_ADPCM_MAX_INDEX+1u),DEV_DATA_READ) && native_adpcm_plain(index,64u,DEV_DATA_READ);
}
static int native_adpcm_exact(uint32_t pc){
    if(!slice_live || slice_yield_flags || dma.running_channels)return 0;
    if(pc!=DEV_NATIVE_ADPCM_ENTRY && pc!=0x020200ACu)return 0;
    if(!native_adpcm_code()){++na_fallbacks[NA_CODE];return 0;}
    if(!native_adpcm_exact_ranges()){++na_exact_refused;return 0;}
    /* The slice's own bound (as the card page step uses inside a slice). */
    uint64_t tick=slice_budget;
    if(timer_deadline[0]<tick)tick=timer_deadline[0];
    if(raster.next_irq_edge<tick)tick=raster.next_irq_edge;
    if(slice_video_edge<tick)tick=slice_video_edge;
    const DevNativeAdpcmBus bus={NULL,native_adpcm_read,native_adpcm_write};
    const DevNativeAdpcmTiming timing={NULL,na_code_cycles,na_mem_cycles,na_refill,na_combine};
    uint64_t c=cycles[0];unsigned stop=0;
    const unsigned n=dev_native_adpcm_step(g_cpu.R,&g_cpu.cpsr,&c,tick,&bus,&timing,&stop);
    require(n>0,"native ADPCM exact step retired nothing");
    cycles[0]=c;contexts[0]=g_cpu;
    ++na_exact_entries;na_exact_instructions+=n;++na_exact_stops[stop<5u?stop:0u];
    return 1;
}
/* One ARM9 turn at pc; returns 1 when a native call replaced the turn. */
static int native_adpcm_turn(uint32_t pc,unsigned thumb){
    if(native_adpcm_mode==3)return !thumb && native_adpcm_exact(pc);
    if(na_shadow.pending && pc==na_shadow.r[15] && thumb==na_shadow.thumb && g_cpu.R[13]==na_shadow.sp &&
       (g_cpu.cpsr&0x1fu)==na_shadow.mode)native_adpcm_compare();
    if(thumb || pc!=DEV_NATIVE_ADPCM_ENTRY)return 0;
    ++na_calls;
    DevNativeAdpcmPlan plan;
    if(native_adpcm_mode==2){
        if(!native_adpcm_check(&plan))return 0;
        const DevNativeAdpcmBus bus={NULL,native_adpcm_read,native_adpcm_write};
        dev_native_adpcm_run(&plan,g_cpu.R,&g_cpu.cpsr,&bus);
        require(plan.cost<=UINT64_MAX-cycles[0],"CPU cycle clock overflow");
        cycles[0]+=plan.cost;contexts[0]=g_cpu;
        ++na_done;na_samples+=plan.samples;na_cycles+=plan.cost;na_guest+=plan.guest_instructions;return 1;
    }
    if(na_shadow.pending){
        if(irq_depth[0]>na_shadow.depth){++na_fallbacks[NA_NESTED];return 0;}
        ++na_abandoned;dev_native_adpcm_shadow_end(&na_shadow.overlay);na_shadow.pending=0;
    }
    if(!native_adpcm_check(&plan))return 0;
    require(dev_native_adpcm_shadow_begin(&na_shadow.overlay,&plan,NULL,native_adpcm_peek),"native ADPCM shadow memory unavailable");
    memcpy(na_shadow.r,g_cpu.R,sizeof(na_shadow.r));na_shadow.cpsr=g_cpu.cpsr;
    DevNativeAdpcmBus overlay=dev_native_adpcm_shadow_bus(&na_shadow.overlay);
    dev_native_adpcm_run(&plan,na_shadow.r,&na_shadow.cpsr,&overlay);
    na_shadow.thumb=(na_shadow.cpsr>>5)&1u;na_shadow.sp=na_shadow.r[13];
    na_shadow.mode=g_cpu.cpsr&0x1fu;na_shadow.depth=irq_depth[0];na_shadow.irq=irq_entries[0];na_shadow.pending=1;
    ++na_done;na_samples+=plan.samples;na_cycles+=plan.cost;na_guest+=plan.guest_instructions;return 0;
}
static void native_adpcm_init(void){
    const char* option=getenv("IVALICE_DEV_NATIVE_ADPCM");
    native_adpcm_mode=!option || !*option?0u:!strcmp(option,"shadow")?1u:!strcmp(option,"1")?2u:!strcmp(option,"exact")?3u:4u;
    require(native_adpcm_mode<4,"IVALICE_DEV_NATIVE_ADPCM must be shadow, 1 or exact");
    na_exact_entries=na_exact_instructions=na_exact_refused=0;memset(na_exact_stops,0,sizeof(na_exact_stops));
    na_calls=na_done=na_samples=na_cycles=na_guest=na_match=na_mismatch=na_interrupted=na_abandoned=0;
    memset(na_fallbacks,0,sizeof(na_fallbacks));
    if(na_shadow.pending)dev_native_adpcm_shadow_end(&na_shadow.overlay);
    memset(&na_shadow,0,sizeof(na_shadow));
    if(native_adpcm_mode)fprintf(stderr,"DEV_NATIVE_ADPCM requested=%s\n",option);
}
static void native_adpcm_report(void){
    if(!native_adpcm_mode)return;
    if(native_adpcm_mode==3){
        fprintf(stderr,"DEV_NATIVE_ADPCM mode=exact entries=%llu instructions=%llu stops=bound:%llu,exit:%llu,index:%llu,pc:%llu refused=code:%llu,ranges:%llu\n",
            na_exact_entries,na_exact_instructions,na_exact_stops[DEV_NATIVE_ADPCM_STOP_BOUND],na_exact_stops[DEV_NATIVE_ADPCM_STOP_EXIT],
            na_exact_stops[DEV_NATIVE_ADPCM_STOP_INDEX],na_exact_stops[DEV_NATIVE_ADPCM_STOP_PC],na_fallbacks[NA_CODE],na_exact_refused);
        return;
    }
    fprintf(stderr,"DEV_NATIVE_ADPCM mode=%s calls=%llu done=%llu samples=%llu charged_cycles=%llu guest_instructions=%llu "
        "fallbacks=count:%llu,align:%llu,index:%llu,address:%llu,code:%llu,dma:%llu,region:%llu,nested:%llu "
        "shadow_match=%llu shadow_mismatch=%llu shadow_interrupted=%llu shadow_abandoned=%llu shadow_pending=%u\n",
        native_adpcm_mode==2?"native":"shadow",na_calls,na_done,na_samples,na_cycles,na_guest,
        na_fallbacks[DEV_NATIVE_ADPCM_COUNT],na_fallbacks[DEV_NATIVE_ADPCM_ALIGN],na_fallbacks[DEV_NATIVE_ADPCM_INDEX],
        na_fallbacks[DEV_NATIVE_ADPCM_ADDRESS],na_fallbacks[NA_CODE],na_fallbacks[NA_DMA],na_fallbacks[NA_REGION],na_fallbacks[NA_NESTED],
        na_match,na_mismatch,na_interrupted,na_abandoned,na_shadow.pending);
}
