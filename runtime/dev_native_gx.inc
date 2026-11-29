/* Native device busy waits stepped exactly: the geometry busy wait
 * (IVALICE_DEV_NATIVE_GXWAIT, ARM9) and the save-chip SPI byte wait
 * (IVALICE_DEV_NATIVE_SPI=exact, ARM7). Runtime glue, included once by
 * ivalice_dev_boot.c; see docs/DEV_LOG_NATIVE_GX_SPI_20261123.md.
 *
 * Census (GXWAIT=census, and always while a switch is on) changes nothing: it
 * counts the guest's passes through each polling loop and measures each
 * loop's per-instruction clock from the guest's own passes, checking that
 * every later pass costs the same. GXSTAT busy reads are also classified by
 * dev_geometry.cpp.
 * Exact stepping (GXWAIT=1, SPI=exact) runs the guest's own loop in C on that
 * clock (dev_native_poll.c), like the card A3 step: every status read happens
 * at the same CPU clock as in reference mode, with that turn's own device
 * catch-up, and a step ends at the first instruction boundary where reference
 * mode would do anything else (the other CPU's turn, a timer/raster/RTC/card/
 * SPI/WiFi edge, a GXFIFO IRQ level that could move, a DMA request) or at the
 * read that finds the device ready. No device is changed by the step itself,
 * so what is drawn or saved, and when, is unchanged. Changed: the loop's
 * instructions are not counted as executed guest instructions. Inside a
 * native slice the step follows the slice's own turns instead (np_bounds). */
/* Cheap per-turn pre-filter: every watched address lies in one of four
 * ranges (ARM9 0x02004D6C-0x02004F90, 0x020B2EC8-0x020B2ED4 and the RAM flag
 * poll 0x0200DFF4-0x0200DFFC, ARM7 0x038028AC-0x03802944), so ordinary turns
 * pay a few subtractions and compares. */
#define NATIVE_POLL_GATE(cpu,pc) ((cpu)?(uint32_t)((pc)-0x038028ACu)<=0x98u:\
    ((uint32_t)((pc)-0x02004D6Cu)<=0x224u || (uint32_t)((pc)-0x020B2EC8u)<=0x0Cu || (uint32_t)((pc)-0x0200DFF4u)<=0x08u))
/* NP_RAM (IVALICE_DEV_NATIVE_RAMPOLL): the ARM9 loop at 0x0200DFF4 that waits
 * for bits of the halfword at 0x02120A0A (main RAM) to clear. Only an IRQ
 * handler, the other CPU or a DMA can clear them, so inside a native slice the
 * loop spins until the slice bound; the step runs those passes in C with the
 * same reads at the same clocks. */
enum {NP_GX,NP_SPI,NP_RAM};
typedef struct NativePollSite {unsigned cpu,group,width;DevPollLoop loop;uint32_t code[3];} NativePollSite;
#define NP_SITES 6u
static const NativePollSite np_site[NP_SITES]={
    /* ARM9 GXSTAT bit 27. #0x8000000 = 0x02 ror 6: shifter carry = bit 31 = 0. */
    {0,NP_GX,4,{0x02004D6Cu,0u,2u,0x04000600u,0x08000000u,0u,0u,0u},{0xE5920000u,0xE3100302u,0x1AFFFFFCu}}, /* ldr r0,[r2]; tst r0,#0x8000000; bne */
    {0,NP_GX,4,{0x02004DE0u,0u,1u,0x04000600u,0x08000000u,0u,0u,0u},{0xE5910000u,0xE3100302u,0x1AFFFFFCu}}, /* ldr r0,[r1]; tst r0,#0x8000000; bne */
    /* ARM7 AUXSPICNT bit 7. #0x80 has no rotation: carry unchanged. */
    {1,NP_SPI,2,{0x038028ACu,1u,2u,0x040001A0u,0x00000080u,2u,0u,0u},{0xE1D210B0u,0xE3110080u,0x1AFFFFFCu}}, /* ldrh r1,[r2]; tst r1,#0x80; bne */
    {1,NP_SPI,2,{0x03802904u,0u,1u,0x040001A0u,0x00000080u,2u,0u,0u},{0xE1D100B0u,0xE3100080u,0x1AFFFFFCu}}, /* ldrh r0,[r1]; tst r0,#0x80; bne */
    {1,NP_SPI,2,{0x0380293Cu,1u,2u,0x040001A0u,0x00000080u,2u,0u,0u},{0xE1D210B0u,0xE3110080u,0x1AFFFFFCu}}, /* ldrh r1,[r2]; tst r1,#0x80; bne */
    /* ARM9 RAM flag: r1 = 0x021209D0 (literal at 0x0200E004), mask in r0. Register tst: carry unchanged. */
    {0,NP_RAM,2,{0x0200DFF4u,2u,1u,0x021209D0u,0u,2u,0x3Au,1u},{0xE1D123BAu,0xE1120000u,0x1AFFFFFCu}}, /* ldrh r2,[r1,#0x3a]; tst r2,r0; bne */
};
/* Other GXSTAT polls, counted only: G3X_GetClipMtx's read and its caller loop. */
#define NP_EXTRA 2u
static const uint32_t np_extra_pc[NP_EXTRA]={0x02004F84u,0x020B2EC8u};
/* Wait jump (IVALICE_DEV_NATIVE_WAIT_JUMP): `span` counts the steps of the
 * current wait (a wait ends at the step whose read finds the device ready);
 * waits[k] counts waits of 2^k .. 2^(k+1)-1 steps. With =1, reused counts the
 * reads not performed by held steps (held_steps). */
#define NP_SPANS 20u
static struct {
    unsigned phase,known;uint64_t at[3];unsigned long long irq;DevPollCosts costs,bad;
    unsigned long long passes,cost_checks,cost_mismatch,steps,stepped,stops[5],fallbacks[4];
    unsigned long long span,waits[NP_SPANS],reused,held_steps,mid_entries,mid_refused;
} np[NP_SITES];
static unsigned long long np_extra[NP_EXTRA],np_in_slice; /* steps taken inside a native slice */
/* Turns of `cpu` that are not instructions (IRQ entries, DMA units, geometry
 * stalls, halt slices). A measured pass counts only if none happened inside it. */
static unsigned long long np_events(unsigned cpu){
    return irq_entries[cpu]+dma.units[cpu]+halt_ticks[cpu]+(cpu?0u:geometry_stall_ticks);
}
static int np_group_on(unsigned group){return group==NP_GX?native_gxwait!=0:group==NP_SPI?native_spi==2:native_rampoll!=0;}
static int np_group_steps(unsigned group){return group==NP_GX?native_gxwait==2:group==NP_SPI?native_spi==2:native_rampoll==2;}
static int np_code_ok(const NativePollSite* s){
    for(unsigned w=0;w<3;++w){uint32_t word=0;
        for(unsigned j=0;j<4;++j){const uint8_t* b=view(s->cpu,s->loop.head+4u*w+j,DEV_FETCH);if(!b)return 0;word|=(uint32_t)*b<<(8*j);}
        if(word!=s->code[w])return 0;
    }
    return 1;
}
static const NativePollSite* np_reading;
static uint32_t np_read(void* context,uint64_t c,unsigned* stop_after){
    (void)context;const NativePollSite* s=np_reading;
    if(slice_live){
        /* A slice continuation turn advances no device: the read itself catches
         * the accessed device up (read_bus -> slice_catch_up), as slice turns do. */
        cycles[s->cpu]=c;
    }else if(!s->cpu){
        /* That ARM9 turn's video/geometry catch-up. GXSTAT reads go through
         * dev_video_read, which does not advance time itself: in reference
         * mode the turn's advance_devices has already brought the geometry
         * engine to this clock. */
        cycles[0]=c;dev_video_time(c/2u);
    }
    else{
        /* That ARM7 turn's card catch-up (advance_devices order), then the read. */
        cycles[1]=c;
        if(!card_idle()){card_sync();if(c>=card.time)check_card(dev_card_advance(&card,c));}
        if(c>card_seen)card_seen=c;
        for(unsigned k=0;k<2;++k)ipc.interrupt_flags[k]|=dev_card_irq(&card,k);
    }
    const uint32_t value=read_bus(s->loop.address+s->loop.offset,s->width);
    *stop_after=((dma.running_channels>>(4u*s->cpu))&15u)!=0;     /* a DMA unit would run next */
    return value;
}
/* Learn/verify the clock from the guest's own passes: turn starts at the
 * load, tst and bne, then the load again, with no IRQ in between. */
static void np_observe(unsigned i,uint32_t pc){
    const uint32_t head=np_site[i].loop.head;const unsigned cpu=np_site[i].cpu;const uint64_t c=cycles[cpu];
    if(pc==head){
        if(np[i].phase==3 && np_events(cpu)==np[i].irq){
            DevPollCosts seen;seen.load=(uint32_t)(np[i].at[1]-np[i].at[0]);seen.test=(uint32_t)(np[i].at[2]-np[i].at[1]);
            seen.branch=(uint32_t)(c-np[i].at[2]);
            const int same=seen.load==np[i].costs.load && seen.test==np[i].costs.test && seen.branch==np[i].costs.branch;
            if(np[i].known<2){np[i].known=np[i].known && same?2u:1u;np[i].costs=seen;} /* confirmed by two equal passes */
            else{++np[i].cost_checks;if(seen.load!=np[i].costs.load || seen.test!=np[i].costs.test || seen.branch!=np[i].costs.branch){if(!np[i].cost_mismatch)np[i].bad=seen;++np[i].cost_mismatch;}}
        }
        ++np[i].passes;np[i].phase=1;np[i].at[0]=c;np[i].irq=np_events(cpu);
    }else if(pc==head+4u && np[i].phase==1){np[i].phase=2;np[i].at[1]=c;}
    else if(pc==head+8u && np[i].phase==2){np[i].phase=3;np[i].at[2]=c;}
    else np[i].phase=0;
}
/* Bounds for a step of `cpu`; 0 when the guest loop must run instead
 * (fallback index in *why: 0 slice yield hint, 3 DMA). */
static int np_bounds(unsigned cpu,DevPollBounds* bounds,unsigned* why){
    uint64_t tick;
    if(slice_live){
        /* Inside a native slice, behave exactly like the slice's own turns (as
         * the card A3 step does, 6a71315): continue while slice_more() would
         * (budget, this CPU's timer deadline, raster edge, video edge) regardless
         * of the other CPU. Slice turns advance devices while a DMA runs, and the
         * yield hint inspects every instruction: in both cases the guest runs. */
        if(slice_yield_flags){*why=0;return 0;}
        if(dma.running_channels){*why=3;return 0;}
        bounds->other_done=1;
        tick=slice_budget;
        if(timer_deadline[cpu]<tick)tick=timer_deadline[cpu];
        if(raster.next_irq_edge<tick)tick=raster.next_irq_edge;
        if(slice_video_edge<tick)tick=slice_video_edge;
    }else{
        if((dma.running_channels>>(4u*cpu))&15u){*why=3;return 0;}
        /* Earliest device event this CPU can observe or that reference mode orders
         * against its turns (as the card A3 step): its timers, raster and RTC
         * edges, a card command with no data phase (IRQ at its deadline); for ARM7
         * the SPI bus and WiFi. */
        bounds->other_done=done[cpu^1u];
        tick=timer_deadline[cpu];
        if(raster.next_irq_edge<tick)tick=raster.next_irq_edge;
        if(rtc.next_clock_edge<tick)tick=rtc.next_clock_edge;
        if(card.busy && !card.length && card.deadline<tick)tick=card.deadline;
        if(cpu){
            if(spi.busy && spi.deadline<tick)tick=spi.deadline;
            const uint64_t radio=dev_wifi_next_event(&wifi);if(radio<tick)tick=radio;
        }
    }
    /* ARM9, both modes: no run-ahead while the GXFIFO IRQ is enabled and the FIFO
     * level could still move. */
    if(!cpu && (ipc.interrupt_enable[0]&(1u<<21)) && !dev_geometry_fifo_static())tick=0;
    bounds->other_cycles=cycles[cpu^1u];bounds->arm7=cpu;bounds->device_tick=tick;
    return 1;
}
/* After a step: outside a slice the last retired instruction's own turn advanced
 * the devices first; slice continuation turns advance none. */
static void np_finish(unsigned cpu,uint64_t start,uint64_t last,uint64_t c){
    if(!slice_live){cycles[cpu]=last;if(last!=start)advance_devices(cpu,0);}
    cycles[cpu]=c;contexts[cpu]=g_cpu;
}
/* entry: 0 at the loop head; 1 at the tst, 2 at the bne (wait jump only). */
static int np_step(unsigned i,unsigned entry){
    const NativePollSite* s=&np_site[i];const unsigned cpu=s->cpu;
    if(np[i].known<2){++np[i].fallbacks[1];return 0;}
    if(g_cpu.R[s->loop.address_reg]!=s->loop.address || !np_code_ok(s)){++np[i].fallbacks[2];return 0;}
    DevPollBounds bounds;unsigned why=0;
    if(!np_bounds(cpu,&bounds,&why)){++np[i].fallbacks[why];return 0;}
    const uint64_t start=cycles[cpu];uint64_t c=start,last=start;
    np_reading=s;
    /* Wait jump: inside a native slice nothing runs between the loop's reads (no other
     * CPU, no DMA: np_bounds, no device advance: slice turns advance none and these
     * reads catch nothing up). A GXSTAT read only reports the geometry engine's state,
     * which only advance_devices moves; a RAM read only reads memory. So every read of
     * this step returns the first read's value: read once, skip the repeats. Not for
     * the SPI sites, whose reads catch the card/SPI device up to the read's clock. */
    unsigned long long reused=0;
    const unsigned held=native_wait_jump==2 && slice_live && s->group!=NP_SPI;
    unsigned retired;
    if(entry){
        /* Mid-pass entry (a slice that starts at the tst or the bne): those one or two
         * guest instructions run in C on the guest's own clock and registers, then the
         * held step continues. They are counted as retired guest instructions, as the
         * guest turns they replace would have been, so instruction counts stay the same. */
        retired=dev_native_poll_step_from(&s->loop,&np[i].costs,entry,g_cpu.R,&g_cpu.cpsr,&c,&last,&bounds,np_read,NULL,&reused);
        if(!retired){++np[i].mid_refused;return 0;}
        steps+=retired<3u-entry?retired:3u-entry;++np[i].mid_entries;
    }else retired=held?dev_native_poll_step_held(&s->loop,&np[i].costs,g_cpu.R,&g_cpu.cpsr,&c,&last,&bounds,np_read,NULL,&reused):
        dev_native_poll_step(&s->loop,&np[i].costs,g_cpu.R,&g_cpu.cpsr,&c,&last,&bounds,np_read,NULL);
    np_finish(cpu,start,last,c);np[i].phase=0;
    ++np[i].steps;np[i].stepped+=retired;++np[i].stops[bounds.stop];if(slice_live)++np_in_slice;
    if(native_wait_jump){
        if(reused){np[i].reused+=reused;++np[i].held_steps;if(s->group==NP_GX)dev_geometry_native_wait_repeat(reused);}
        ++np[i].span;
        if(bounds.stop==3){unsigned k=0;while(k+1u<NP_SPANS && (np[i].span>>(k+1u)))++k;++np[i].waits[k];np[i].span=0;}
    }
    return 1;
}
/* G3X_GetClipMtx retry loop (dev_native_clip_step): eleven instructions per
 * busy pass, learned and checked the same way. */
static const uint32_t npc_caller[4]={0xE1A00004u,0xEBFD4829u,0xE3500000u,0x1AFFFFFBu};  /* mov r0,r4; bl 02004F78; cmp r0,#0; bne 020B2EC8 */
static const uint32_t npc_callee[7]={0xE92D4008u,0xE59F2020u,0xE1A01000u,0xE5920000u,      /* stmdb sp!,{r3,lr}; ldr r2,[pc,#0x20]; mov r1,r0; ldr r0,[r2] */
                                     0xE3100302u,0x13E00000u,0x18BD8008u};                 /* tst r0,#0x8000000; mvnne r0,#0; ldmne sp!,{r3,pc} */
static struct {
    unsigned phase,known;uint64_t at[DEV_NATIVE_CLIP_OPS];unsigned long long irq;DevClipCosts costs;
    unsigned long long passes,cost_checks,cost_mismatch,steps,stepped,stops[5],fallbacks[4];
} npc;
static int npc_words(uint32_t address,const uint32_t* words,unsigned count){
    for(unsigned w=0;w<count;++w){uint32_t word=0;
        for(unsigned j=0;j<4;++j){const uint8_t* b=view(0,address+4u*w+j,DEV_FETCH);if(!b)return 0;word|=(uint32_t)*b<<(8*j);}
        if(word!=words[w])return 0;
    }
    return 1;
}
static int npc_code_ok(void){
    static const uint32_t literal=0x04000600u;
    return npc_words(0x020B2EC8u,npc_caller,4) && npc_words(0x02004F78u,npc_callee,7) && npc_words(0x02004FA4u,&literal,1);
}
static uint32_t npc_load(void* context,uint32_t a){(void)context;return read_bus(a,4);}
static void npc_store(void* context,uint32_t a,uint32_t v){(void)context;write_bus(a,v,4);}
static void npc_observe(uint32_t pc){
    const uint64_t c=cycles[0];unsigned k=DEV_NATIVE_CLIP_OPS;
    for(unsigned i=0;i<DEV_NATIVE_CLIP_OPS;++i)if(dev_native_clip_pc[i]==pc){k=i;break;}
    if(k==0){
        if(npc.phase==DEV_NATIVE_CLIP_OPS && np_events(0)==npc.irq){
            DevClipCosts seen;
            for(unsigned i=0;i+1<DEV_NATIVE_CLIP_OPS;++i)seen.op[i]=(uint32_t)(npc.at[i+1]-npc.at[i]);
            seen.op[DEV_NATIVE_CLIP_OPS-1]=(uint32_t)(c-npc.at[DEV_NATIVE_CLIP_OPS-1]);
            if(npc.known<2){npc.known=npc.known && !memcmp(&seen,&npc.costs,sizeof(seen))?2u:1u;npc.costs=seen;}
            else{++npc.cost_checks;if(memcmp(&seen,&npc.costs,sizeof(seen)))++npc.cost_mismatch;}
        }
        ++npc.passes;npc.phase=1;npc.at[0]=c;npc.irq=np_events(0);
    }else if(k<DEV_NATIVE_CLIP_OPS && npc.phase==k){npc.at[k]=c;npc.phase=k+1;}
    else if(k<DEV_NATIVE_CLIP_OPS)npc.phase=0;
}
static int npc_step(void){
    if(npc.known<2){++npc.fallbacks[1];return 0;}
    if(!npc_code_ok()){++npc.fallbacks[2];return 0;}
    DevPollBounds bounds;unsigned why=0;
    if(!np_bounds(0,&bounds,&why)){++npc.fallbacks[why];return 0;}
    const uint64_t start=cycles[0];uint64_t c=start,last=start;
    np_reading=&np_site[0];                                     /* GXSTAT read on ARM9 */
    const unsigned retired=dev_native_clip_step(&npc.costs,g_cpu.R,&g_cpu.cpsr,&c,&last,&bounds,np_read,npc_load,npc_store,NULL);
    np_finish(0,start,last,c);npc.phase=0;if(slice_live)++np_in_slice;
    ++npc.steps;npc.stepped+=retired;++npc.stops[bounds.stop];
    return 1;
}
/* One turn of `cpu` at pc; returns 1 when a native step replaced the turn. */
static int native_poll_turn(unsigned cpu,uint32_t pc,unsigned thumb){
    if(thumb)return 0;
    if(!cpu)for(unsigned k=0;k<NP_EXTRA;++k)if(pc==np_extra_pc[k])++np_extra[k];
    if(!cpu && native_gxwait && (pc-0x020B2EC8u<=0x0Cu || pc-0x02004F78u<=0x18u)){
        npc_observe(pc);
        if(pc==0x020B2EC8u && native_gxwait==2)return npc_step();
    }
    for(unsigned i=0;i<NP_SITES;++i){
        const NativePollSite* s=&np_site[i];
        if(s->cpu!=cpu || pc-s->loop.head>8u || !np_group_on(s->group))continue;
        np_observe(i,pc);
        if(!np_group_steps(s->group))return 0;
        if(pc==s->loop.head)return np_step(i,0);
        /* Wait jump: a slice that starts in the middle of a pass enters the step there. */
        return native_wait_jump==2 && slice_live && s->group!=NP_SPI && np_step(i,(pc-s->loop.head)/4u);
    }
    return 0;
}
/* Block runner: hand a watched loop back to run_one_body. */
static int native_poll_watch(unsigned cpu,uint32_t pc,unsigned thumb){
    if(thumb)return 0;
    for(unsigned i=0;i<NP_SITES;++i)if(np_site[i].cpu==cpu && pc-np_site[i].loop.head<=8u && np_group_on(np_site[i].group))return 1;
    return !cpu && native_gxwait && (pc-0x020B2EC8u<=0x0Cu || pc-0x02004F78u<=0x18u);
}
static void native_poll_reset(void){memset(np,0,sizeof(np));memset(np_extra,0,sizeof(np_extra));memset(&npc,0,sizeof(npc));np_in_slice=0;}
static void native_poll_report(void){
    if(native_gxwait)dev_geometry_native_wait_report();
    for(unsigned i=0;i<NP_SITES;++i){
        const NativePollSite* s=&np_site[i];if(!np_group_on(s->group))continue;
        fprintf(stderr,"%s mode=%s loop=%08x passes=%llu costs=%u,%u,%u known=%u cost_checks=%llu cost_mismatch=%llu first_mismatch=%u,%u,%u "
            "steps=%llu stepped_instructions=%llu stops=other:%llu,device:%llu,ready:%llu,dma:%llu fallbacks=yield:%llu,unlearned:%llu,code:%llu,dma:%llu\n",
            s->group==NP_GX?"DEV_NATIVE_GXWAIT":s->group==NP_SPI?"DEV_NATIVE_SPIWAIT":"DEV_NATIVE_RAMPOLL",np_group_steps(s->group)?"exact":"census",s->loop.head,np[i].passes,
            np[i].costs.load,np[i].costs.test,np[i].costs.branch,np[i].known,np[i].cost_checks,np[i].cost_mismatch,
            np[i].bad.load,np[i].bad.test,np[i].bad.branch,np[i].steps,np[i].stepped,
            np[i].stops[1],np[i].stops[2],np[i].stops[3],np[i].stops[4],np[i].fallbacks[0],np[i].fallbacks[1],np[i].fallbacks[2],np[i].fallbacks[3]);
    }
    if(native_wait_jump)for(unsigned i=0;i<NP_SITES;++i){
        const NativePollSite* s=&np_site[i];if(!np_group_on(s->group) || !np[i].steps)continue;
        fprintf(stderr,"DEV_NATIVE_WAIT_JUMP loop=%08x mode=%s held_steps=%llu reused_reads=%llu mid_pass_entries=%llu mid_pass_refused=%llu open_wait_steps=%llu waits_by_steps_log2=",
            s->loop.head,native_wait_jump==2 && s->group!=NP_SPI?"held":"census",np[i].held_steps,np[i].reused,np[i].mid_entries,np[i].mid_refused,np[i].span);
        unsigned top=0;for(unsigned k=0;k<NP_SPANS;++k)if(np[i].waits[k])top=k+1u;
        for(unsigned k=0;k<top;++k)fprintf(stderr,"%s%llu",k?",":"",np[i].waits[k]);
        fprintf(stderr,"\n");
    }
    if(!native_gxwait)return;
    fprintf(stderr,"DEV_NATIVE_GXWAIT_OTHER getclipmtx_reads=%llu clip_loop_passes=%llu steps_in_slices=%llu\n",np_extra[0],np_extra[1],np_in_slice);
    fprintf(stderr,"DEV_NATIVE_GXWAIT mode=%s loop=clipmtx passes=%llu costs=",native_gxwait==2?"exact":"census",npc.passes);
    for(unsigned i=0;i<DEV_NATIVE_CLIP_OPS;++i)fprintf(stderr,"%s%u",i?",":"",npc.costs.op[i]);
    fprintf(stderr," known=%u cost_checks=%llu cost_mismatch=%llu steps=%llu stepped_instructions=%llu stops=other:%llu,device:%llu,ready:%llu,dma_or_return:%llu "
        "fallbacks=yield:%llu,unlearned:%llu,code:%llu,dma:%llu\n",npc.known,npc.cost_checks,npc.cost_mismatch,npc.steps,npc.stepped,
        npc.stops[1],npc.stops[2],npc.stops[3],npc.stops[4],npc.fallbacks[0],npc.fallbacks[1],npc.fallbacks[2],npc.fallbacks[3]);
}
