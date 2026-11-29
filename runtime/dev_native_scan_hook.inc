/* Native-mode linear key scans: shop item search (ARM9 0x020F14E4, overlay)
 * and the key -> handler table walk (0x0203C0A4). docs/DEV_LOG_NATIVE_SCAN_20261124.md;
 * logic in dev_native_scan.c. Included once by ivalice_dev_boot.c; uses its globals.
 * IVALICE_DEV_NATIVE_SCAN=1: at the loop head, when the code words match and
 * the scanned range is plain memory, the remaining iterations run in one ARM9
 * turn; every entry load goes through read_bus; registers and flags are exact;
 * the guest continues at the found path or after the loop. Changed timing only.
 * =shadow changes nothing: it predicts the exit at the loop head and compares
 * registers and flags when the guest reaches that exit. */
enum {SC_CODE=DEV_NATIVE_SCAN_CHECKS,SC_DMA,SC_REGION,SC_NESTED,SC_REASONS};
static unsigned native_scan_mode; /* 0 off, 1 shadow, 2 native */
static unsigned long long sc_calls[DEV_NATIVE_SCANS],sc_done[DEV_NATIVE_SCANS],sc_found[DEV_NATIVE_SCANS],sc_entries[DEV_NATIVE_SCANS],
    sc_guest,sc_cycles,sc_fallbacks[SC_REASONS],sc_match,sc_mismatch,sc_interrupted,sc_abandoned;
static struct {unsigned pending,scan,mode,depth,found;uint32_t r[16],cpsr,sp;unsigned long long irq;} sc_shadow;
/* Code words as little-endian bytes, checked with the selector's own byte checker. */
static uint8_t sc_code_bytes[DEV_NATIVE_SCANS][64];static unsigned sc_code_ready[DEV_NATIVE_SCANS];
static int native_scan_code(const DevNativeScan* s){
    const unsigned k=(unsigned)(s-dev_native_scans);
    if(!sc_code_ready[k]){
        for(unsigned i=0;i<s->words;++i)
            for(unsigned j=0;j<4;++j)sc_code_bytes[k][4u*i+j]=(uint8_t)(s->code[i]>>(8*j));
        sc_code_ready[k]=1;
    }
    return valid_bytes(0,s->head,4u*s->words,sc_code_bytes[k]);
}
static uint32_t native_scan_read(void* context,uint32_t a,unsigned n){(void)context;return read_bus(a,n);}
static uint32_t native_scan_peek(void* context,uint32_t a,unsigned n){
    (void)context;uint32_t v=0;
    for(unsigned i=0;i<n;++i){const uint8_t* b=view(0,a+i,DEV_DATA_READ);require(b!=NULL,"native scan shadow peek");v|=(uint32_t)*b<<(8*i);}
    return v;
}
static int native_scan_check(int scan,DevNativeScanPlan* plan){
    if(!native_scan_code(&dev_native_scans[scan])){++sc_fallbacks[SC_CODE];return 0;}
    const DevNativeScanCheck check=dev_native_scan_plan((unsigned)scan,g_cpu.R,plan);
    if(check!=DEV_NATIVE_SCAN_OK){++sc_fallbacks[check];return 0;}
    if(dma.running_channels){++sc_fallbacks[SC_DMA];return 0;}
    for(uint64_t p=plan->first,end=(uint64_t)plan->first+plan->bytes;p<end;p=(p|0xfffu)+1u)
        if(!view(0,(uint32_t)p,DEV_DATA_READ)){++sc_fallbacks[SC_REGION];return 0;}
    return 1;
}
static void native_scan_compare(void){
    const char* bad=NULL;unsigned where=0;
    for(unsigned i=0;i<16 && !bad;++i)if(g_cpu.R[i]!=sc_shadow.r[i]){bad="registers";where=i;}
    if(!bad && (g_cpu.cpsr>>28)!=(sc_shadow.cpsr>>28))bad="flags";
    sc_interrupted+=irq_entries[0]!=sc_shadow.irq;
    if(!bad)++sc_match;
    else if(++sc_mismatch<=8)fprintf(stderr,"DEV_NATIVE_SCAN_MISMATCH call=%llu scan=%s field=%s reg=%u\n",
        sc_match+sc_mismatch,dev_native_scans[sc_shadow.scan].name,bad,where);
    sc_shadow.pending=0;
}
/* One ARM9 turn at pc; returns 1 when a native scan replaced the turn. */
/* ---- =exact: the loop's own instructions in C, same clock, slice-bounded ---- */
static unsigned long long sc_exact_entries,sc_exact_instructions,sc_exact_stops[4];
static uint32_t sc_code_cycles(void* c,uint32_t pc){(void)c;return nds_code_numc(pc,NDS_ARM9_CODE_K(pc,0));}
static uint32_t sc_mem_cycles(void* c,uint32_t a,uint32_t width,uint32_t seq){(void)c;return runtime_mem_cycles(a,width,seq);}
static uint32_t sc_refill(void* c,uint32_t target){(void)c;return arm9_refill_cycles(target);}
static uint32_t sc_combine(uint32_t code,uint32_t data,uint32_t internal,uint32_t has_data){return arm9_cycle_combine(code,data,internal,has_data);}
static int native_scan_exact(int scan){
    if(!slice_live || slice_yield_flags)return 0;
    DevNativeScanPlan plan;
    if(!native_scan_check(scan,&plan))return 0;
    uint64_t tick=slice_budget;
    if(timer_deadline[0]<tick)tick=timer_deadline[0];
    if(raster.next_irq_edge<tick)tick=raster.next_irq_edge;
    if(slice_video_edge<tick)tick=slice_video_edge;
    const DevNativeScanBus bus={NULL,native_scan_read};
    const DevNativeScanTiming timing={NULL,sc_code_cycles,sc_mem_cycles,sc_refill,sc_combine};
    uint64_t c=cycles[0];unsigned stop=0;
    const unsigned n=dev_native_scan_step((unsigned)scan,g_cpu.R,&g_cpu.cpsr,&c,tick,&bus,&timing,&stop);
    require(n>0,"native scan exact step retired nothing");
    cycles[0]=c;contexts[0]=g_cpu;
    ++sc_done[scan];++sc_exact_entries;sc_exact_instructions+=n;++sc_exact_stops[stop<4u?stop:0u];
    return 1;
}
static int native_scan_turn(uint32_t pc,unsigned thumb){
    if(native_scan_mode==3){
        if(thumb)return 0;
        const int scan=dev_native_scan_at(pc);
        if(scan<0)return 0;
        ++sc_calls[scan];return native_scan_exact(scan);
    }
    if(sc_shadow.pending && !thumb && g_cpu.R[13]==sc_shadow.sp && (g_cpu.cpsr&0x1fu)==sc_shadow.mode){
        const DevNativeScan* s=&dev_native_scans[sc_shadow.scan];
        const unsigned z=(g_cpu.cpsr>>30)&1u;
        const int at_found=pc==s->found_pc && z,at_end=pc==s->end_pc;
        /* Either exit ends the watched loop; the wrong one is a mismatch (registers differ). */
        if(at_found || at_end)native_scan_compare();
    }
    if(thumb)return 0;
    const int scan=dev_native_scan_at(pc);
    if(scan<0)return 0;
    if(sc_shadow.pending){
        /* The guest loop itself returns to the head on every iteration. */
        if((unsigned)scan==sc_shadow.scan && g_cpu.R[13]==sc_shadow.sp && irq_depth[0]==sc_shadow.depth)return 0;
        if(irq_depth[0]>sc_shadow.depth){++sc_fallbacks[SC_NESTED];return 0;}
        ++sc_abandoned;sc_shadow.pending=0;
    }
    ++sc_calls[scan];
    DevNativeScanPlan plan;
    if(!native_scan_check(scan,&plan))return 0;
    if(native_scan_mode==2){
        const DevNativeScanBus bus={NULL,native_scan_read};
        const DevNativeScanResult res=dev_native_scan_run(&plan,g_cpu.R,&g_cpu.cpsr,&bus);
        const uint64_t cost=DEV_NATIVE_SCAN_CALL_CYCLES+(uint64_t)DEV_NATIVE_SCAN_ENTRY_CYCLES*res.iterations;
        require(cost<=UINT64_MAX-cycles[0],"CPU cycle clock overflow");
        cycles[0]+=cost;contexts[0]=g_cpu;
        ++sc_done[scan];sc_found[scan]+=res.found;sc_entries[scan]+=res.iterations;sc_guest+=res.guest_instructions;sc_cycles+=cost;
        return 1;
    }
    memcpy(sc_shadow.r,g_cpu.R,sizeof(sc_shadow.r));sc_shadow.cpsr=g_cpu.cpsr;
    const DevNativeScanBus peek={NULL,native_scan_peek};
    const DevNativeScanResult res=dev_native_scan_run(&plan,sc_shadow.r,&sc_shadow.cpsr,&peek);
    sc_shadow.scan=(unsigned)scan;sc_shadow.found=res.found;sc_shadow.sp=g_cpu.R[13];sc_shadow.mode=g_cpu.cpsr&0x1fu;
    sc_shadow.depth=irq_depth[0];sc_shadow.irq=irq_entries[0];sc_shadow.pending=1;
    ++sc_done[scan];sc_found[scan]+=res.found;sc_entries[scan]+=res.iterations;sc_guest+=res.guest_instructions;
    return 0;
}
static void native_scan_init(void){
    const char* option=getenv("IVALICE_DEV_NATIVE_SCAN");
    native_scan_mode=!option || !*option?0u:!strcmp(option,"shadow")?1u:!strcmp(option,"1")?2u:!strcmp(option,"exact")?3u:4u;
    require(native_scan_mode<4,"IVALICE_DEV_NATIVE_SCAN must be shadow, 1 or exact");
    sc_exact_entries=sc_exact_instructions=0;memset(sc_exact_stops,0,sizeof(sc_exact_stops));
    memset(sc_calls,0,sizeof(sc_calls));memset(sc_done,0,sizeof(sc_done));memset(sc_found,0,sizeof(sc_found));
    memset(sc_entries,0,sizeof(sc_entries));memset(sc_fallbacks,0,sizeof(sc_fallbacks));
    sc_guest=sc_cycles=sc_match=sc_mismatch=sc_interrupted=sc_abandoned=0;memset(&sc_shadow,0,sizeof(sc_shadow));
    if(native_scan_mode)fprintf(stderr,"DEV_NATIVE_SCAN requested=%s\n",option);
}
static void native_scan_report(void){
    if(!native_scan_mode)return;
    if(native_scan_mode==3){
        fprintf(stderr,"DEV_NATIVE_SCAN mode=exact calls=item:%llu,quest:%llu entries=%llu instructions=%llu stops=bound:%llu,found:%llu,end:%llu fallbacks=count:%llu,align:%llu,address:%llu,code:%llu,dma:%llu,region:%llu\n",
            sc_calls[0],sc_calls[1],sc_exact_entries,sc_exact_instructions,sc_exact_stops[DEV_NATIVE_SCAN_STOP_BOUND],sc_exact_stops[DEV_NATIVE_SCAN_STOP_FOUND],
            sc_exact_stops[DEV_NATIVE_SCAN_STOP_END],sc_fallbacks[DEV_NATIVE_SCAN_COUNT],sc_fallbacks[DEV_NATIVE_SCAN_ALIGN],sc_fallbacks[DEV_NATIVE_SCAN_ADDRESS],
            sc_fallbacks[SC_CODE],sc_fallbacks[SC_DMA],sc_fallbacks[SC_REGION]);
        return;
    }
    fprintf(stderr,"DEV_NATIVE_SCAN mode=%s calls=item:%llu,quest:%llu done=item:%llu,quest:%llu found=item:%llu,quest:%llu "
        "entries=item:%llu,quest:%llu guest_instructions=%llu charged_cycles=%llu fallbacks=count:%llu,align:%llu,address:%llu,code:%llu,"
        "dma:%llu,region:%llu,nested:%llu shadow_match=%llu shadow_mismatch=%llu shadow_interrupted=%llu shadow_abandoned=%llu shadow_pending=%u\n",
        native_scan_mode==2?"native":"shadow",sc_calls[0],sc_calls[1],sc_done[0],sc_done[1],sc_found[0],sc_found[1],sc_entries[0],sc_entries[1],
        sc_guest,sc_cycles,sc_fallbacks[DEV_NATIVE_SCAN_COUNT],sc_fallbacks[DEV_NATIVE_SCAN_ALIGN],sc_fallbacks[DEV_NATIVE_SCAN_ADDRESS],
        sc_fallbacks[SC_CODE],sc_fallbacks[SC_DMA],sc_fallbacks[SC_REGION],sc_fallbacks[SC_NESTED],
        sc_match,sc_mismatch,sc_interrupted,sc_abandoned,sc_shadow.pending);
}
