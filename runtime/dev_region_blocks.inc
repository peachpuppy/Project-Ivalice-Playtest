/* Region (whole-function) block execution under native slices, and the exact
 * per-row execution counter that chooses the regions.
 * Included once by ivalice_dev_boot.c. Design: docs/DESIGN_REGION_BLOCKS_01.md.
 *
 * IVALICE_DEV_BLOCKS=fast (requires IVALICE_DEV_NATIVE_SLICE): the package's block
 * table holds region functions built by tools/prepare_region_blocks.py. Each is
 * the verbatim per-instruction code of a group of guest instructions, stitched
 * with labels, so that after each instruction it can continue at the next one
 * without returning to the scheduler. A region is used only after every one of
 * its instructions was selected once by the ordinary selector (exactly the row it
 * was built from) and only while the code-write watch and mapping epoch prove
 * those bytes unchanged. At each boundary the block continues only if the next
 * ordinary slice turn would execute the next instruction normally: no exit
 * request, no frame completed since the slice started, slice bound not reached, no DMA, halt, hook address, IRQ return or
 * stop address, valid mode and no pending IRQ. Blocks change only how a slice
 * dispatches instructions, not what it decides, so a run with blocks must be
 * bit-identical to the same slice run without them.
 *
 * IVALICE_DEV_BLOCKS=lean: the same, and the runtime also publishes the state that
 * lets lean region code (tools/prepare_region_blocks.py --lean,
 * runtime/dev_region_lean.h) pass a boundary inline. See rb_lean_arm.
 *
 * IVALICE_DEV_ROW_COUNTS=<file>: count every executed native row (any mode) and
 * write "cpu pc thumb count version vaddr vsize deps fnv" lines at the end. */

static DevBlockWatch* rb_watch;
static uint32_t rb_watch_epoch; /* rb_map_epoch: declared with rb_fast in ivalice_dev_boot.c */
typedef struct RbRegion {unsigned cpu,first,rows;} RbRegion;
static RbRegion* rb_regions;
static DevRegionState* rb_state;
static unsigned rb_region_count,rb_running,rb_mode_seen,rb_cpu_mask=3u;
static unsigned* rb_region_of[2];
static unsigned long long rb_entries,rb_refused,rb_validations,rb_validated_rows,rb_failed,rb_continued,rb_leaves,rb_watch_hits,rb_stops[6];
static unsigned long long* rb_row_counts[2];
static const char* rb_counts_path;
static unsigned char* rb_lean_free; /* per region: no row is a hook, IRQ-return or stop address */
static unsigned long long rb_lean_arms;
static uint32_t* rb_block_of[2]; /* IVALICE_DEV_BLOCK_ROW_MAP: bank row -> block row, UINT32_MAX none */
/* IVALICE_DEV_BLOCKS_CHAIN (rb_chain): 0 off, 1 on, 2 check; a leave seen; counters; leave-target row memo. */
static unsigned rb_chain_on,rb_left;
static unsigned long long rb_chains,rb_chains_lean,rb_chain_checks,rb_chain_stops[DEV_CHAIN_REASONS];
/* The memo of chain hops and scheduler turns (rb_chain_memo; dev_region_chain.h
 * DevChainSet: two 32-byte slots per 64-byte set). Each slot holds, for one PC: its block
 * row, region and region function, whether a native-routine hook can act at it
 * (rb_hook_addr, fixed for a run), and its row's rb_selected record (kept equal by
 * rb_validate). Slow frames 2 (docs/DEV_LOG_SLOW_FRAMES_2_20261126.md): one cache line per
 * lookup instead of three tables, and two ways per set. rb_memo_raw: the allocations. */
static DevChainSet* rb_memo[2];
static void* rb_memo_raw[2];
/* speed-964: set bits of rb_memo (IVALICE_DEV_CHAIN_MEMO_BITS=8..16, default DEV_CHAIN_SET_BITS),
 * and the bits rb_memo_raw was allocated with. */
static unsigned rb_memo_bits=DEV_CHAIN_SET_BITS,rb_memo_raw_bits[2];
static unsigned long long rb_memo_fills;
/* Per block row: the bank row the full selector chose when its region was last validated
 * (NULL when that row failed). While the region is runnable the ordinary selector gives
 * exactly that row again (the code-write watch and the mapping epoch prove its compared
 * bytes unchanged), which lets a scheduler turn enter the region without selecting
 * (rb_turn_entry). */
static const NdsDispatchEntry** rb_selected[2];
static unsigned long long rb_turn_entries,rb_turn_checks;
static unsigned rb_block_check;static unsigned long long rb_block_checks;

static void rb_frame_log_open(void);
static void rb_slice_log_open(void);
static int rb_hook_maybe(unsigned cpu,uint32_t pc,unsigned thumb){
    /* A superset of the addresses where a native-routine hook in run_one_body can
     * act. Stopping there is always safe: the ordinary turn then runs the hook.
     * New run_one_body hooks must be added here (the blocks-on vs blocks-off
     * bit-identical check fails otherwise). */
    /* Device poll steps (dev_native_gx.inc), both CPUs: the GX loops, the
     * GetClipMtx retry loop and the ARM7 SPI loops all lie inside the gate. */
    if(NATIVE_POLL_ANY && NATIVE_POLL_GATE(cpu,pc))return 1;
    if(cpu)return 0;
    if((native_card_mode || card_page_log) && !thumb && (pc==DEV_NATIVE_CARD_LOOP || pc==DEV_NATIVE_CARD_EXIT))return 1;
    if((native_search_mode || native_tp_mode) && NATIVE_SEARCH_TP_GATE(pc))return 1;
    if(wide_terrain && !thumb && pc==WIDE_TERRAIN_TEST)return 1;
    if (is_spin_wait_loop(pc, thumb) || is_traced_screen_swap(pc, thumb)) return 1;
    if(native_mi_mode && (nm_shadow.pending || (!thumb && pc-0x020093B8u<=0x020094B4u-0x020093B8u)))return 1;
    /* Stage-1 routines (dev_native_adpcm_hook.inc, dev_native_scan_hook.inc): the
     * ADPCM routine's whole range (=exact can resume at any of its instructions'
     * hook points), the two scan loop heads, and every PC while a shadow call is
     * pending (its compare runs at the guest's return / loop exit). */
    if(native_adpcm_mode && (na_shadow.pending || (!thumb && pc-DEV_NATIVE_ADPCM_ENTRY<4u*DEV_NATIVE_ADPCM_WORDS)))return 1;
    if(native_scan_mode && (sc_shadow.pending || (!thumb && dev_native_scan_at(pc)>=0)))return 1;
    return 0;
}
/* rb_hook_maybe split in two for the lean boundary: rb_hook_maybe(cpu,pc,thumb) ==
 * rb_hook_pending(cpu) || rb_hook_addr(cpu,pc,thumb), checked for every region row
 * at validation (so a hook added only to rb_hook_maybe stops lean mode loudly). The
 * address part is fixed for a run (the modes are); the pending part changes only
 * in the hook turns of run_one_body, never inside region code. */
static int rb_hook_pending(unsigned cpu){
    if(cpu)return 0;
    return ((native_search_mode || native_tp_mode) && ns_shadow.pending) || (native_mi_mode && nm_shadow.pending) ||
           (native_adpcm_mode && na_shadow.pending) || (native_scan_mode && sc_shadow.pending);
}
static int rb_hook_addr(unsigned cpu,uint32_t pc,unsigned thumb){
    /* Device and RAM poll steps (dev_native_gx.inc), both CPUs; same gate as rb_hook_maybe. */
    if(NATIVE_POLL_ANY && NATIVE_POLL_GATE(cpu,pc))return 1;
    if(cpu)return 0;
    if((native_card_mode || card_page_log) && !thumb && (pc==DEV_NATIVE_CARD_LOOP || pc==DEV_NATIVE_CARD_EXIT))return 1;
    if((native_search_mode || native_tp_mode) && (pc==DEV_NATIVE_SEARCH_ENTRY ||
       (uint32_t)(pc-DEV_NATIVE_TPWAIT_ENTRY)<=DEV_NATIVE_TPWAIT_EXIT-DEV_NATIVE_TPWAIT_ENTRY))return 1;
    if(wide_terrain && !thumb && pc==WIDE_TERRAIN_TEST)return 1;
    if (is_spin_wait_loop(pc, thumb) || is_traced_screen_swap(pc, thumb)) return 1;
    if(native_mi_mode && !thumb && pc-0x020093B8u<=0x020094B4u-0x020093B8u)return 1;
    if(native_adpcm_mode && !thumb && pc-DEV_NATIVE_ADPCM_ENTRY<4u*DEV_NATIVE_ADPCM_WORDS)return 1;
    if(native_scan_mode && !thumb && dev_native_scan_at(pc)>=0)return 1;
    return 0;
}
static void rb_note_write(const uint8_t* first,const uint8_t* last){
    const uint32_t hit=dev_block_watch_hit(rb_watch,first,last);
    if(!hit)return;
    ++rb_watch_hits;
    if(hit==DEV_BLOCK_WATCH_MULTI){++rb_watch_epoch;rb_exit=1;return;}
    rb_state[hit-1u].state=DEV_REGION_UNKNOWN;
    if(rb_running==hit)rb_exit=1;
}
/* Watch the host bytes the selector compares for [a, a+n), resolved chunk by chunk
 * exactly as valid_bytes resolves them (selection runs with dma_bus 0). */
static void rb_mark_range(uint32_t region,unsigned cpu,uint32_t a,size_t n){
    if(!n || (uint64_t)n>0x100000000ull-(uint64_t)a)return;
    uint64_t current=a;size_t offset=0;
    while(offset<n){
        size_t chunk=n-offset,boundary=0x1000u-((uint32_t)current&0xfffu);
        if(chunk>boundary)chunk=boundary;
        size_t span=0;const uint8_t* bytes=dev_cp15_resolve(&cp15,cpu,(uint32_t)current,DEV_FETCH,&span);
        if(bytes){if(chunk>span)chunk=span;}
        else bytes=locate(cpu,(uint32_t)current,chunk,DEV_R|DEV_X);
        if(!bytes){bytes=view(cpu,(uint32_t)current,DEV_FETCH);chunk=1;}
        if(bytes)dev_block_watch_mark(rb_watch,bytes,bytes+chunk-1,region);
        offset+=chunk;current+=chunk;
    }
}
static void rb_mark_row(uint32_t region,unsigned cpu,const NdsDispatchEntry* e){
    const NdsStaticValidation* v=e->validation;
    if(!v || !v->expected)return;
    rb_mark_range(region,cpu,v->addr,v->size);
    if(v->dependency_count<=1024 && v->dependencies)
        for(unsigned j=0;j<v->dependency_count;++j)rb_mark_range(region,cpu,v->dependencies[j].addr,v->dependencies[j].size);
}
/* Select every instruction of the region now. It is runnable when each one gives
 * exactly the row its code was copied from. The compared bytes of that row and of
 * every earlier version at the same address are watched: if any of them changes,
 * the ordinary selector might answer differently. */
static void rb_validate(uint32_t r){
    const RbRegion* g=&rb_regions[r];const DevBlockBank* b=&profile->blocks[g->cpu];const DevNativeBank* bank=&profile->banks[g->cpu];
    int ok=1,free_rows=1;
    ++rb_validations;
    for(unsigned i=g->first;i<g->first+g->rows;++i){
        const uint32_t pc=b->rows[i].addr;const unsigned thumb=b->rows[i].thumb;
        if(rb_lean){
            if(rb_hook_maybe(g->cpu,pc,thumb)!=(rb_hook_pending(g->cpu) || rb_hook_addr(g->cpu,pc,thumb)))
                dev_fail("region lean: rb_hook_addr does not match rb_hook_maybe");
            if(rb_hook_addr(g->cpu,pc,thumb) || (pc==DEV_IRQ_RETURN && !thumb) ||
               (pc==profile->stops[g->cpu].pc && thumb==profile->stops[g->cpu].thumb))free_rows=0;
        }
        const NdsDispatchEntry* selected=NULL;
        const DevNativeSelection s=full_select(g->cpu,pc,thumb,&selected);
        if(s!=DEV_NATIVE_MATCH || selected->fn!=b->verified[i]){ok=0;selected=NULL;}
        if(rb_selected[g->cpu]){
            rb_selected[g->cpu][i]=selected;
            /* The memo slot of row i (if remembered) carries this record too. */
            DevChainSlot* const m=rb_memo[g->cpu]?dev_chain_find_n(rb_memo[g->cpu],rb_memo_bits,pc,thumb):NULL;
            if(m && m->row1==i+1u)m->sel=selected;
        }
        unsigned lower=0,upper=bank->count;
        while(lower<upper){unsigned mid=lower+(upper-lower)/2;const NdsDispatchEntry* e=&bank->entries[mid];
            if(e->addr<pc || (e->addr==pc && e->thumb<thumb))lower=mid+1;else upper=mid;}
        for(unsigned k=lower;k<bank->count && bank->entries[k].addr==pc && bank->entries[k].thumb==thumb;++k){
            rb_mark_row(r,g->cpu,&bank->entries[k]);
            if(&bank->entries[k]==selected)break;
        }
        ++rb_validated_rows;
    }
    rb_failed+=!ok;
    if(rb_lean)rb_lean_free[r]=(unsigned char)free_rows;
    rb_state[r].state=ok?DEV_REGION_VALID:DEV_REGION_FAILED;rb_state[r].map_epoch=rb_map_epoch;rb_state[r].watch_epoch=rb_watch_epoch;
}
/* Lean boundary (IVALICE_DEV_BLOCKS=lean). After rb_continue (or the ordinary turn
 * that enters a region) has decided to run the next instruction, publish whether
 * the FOLLOWING boundaries may continue inline. rb_continue stops for: rb_exit, the
 * slice bound, DMA, halt, a hook / IRQ-return / stop address, an invalid mode, or
 * an enabled pending IRQ. ok=1 promises that, until something clears ok or sets
 * rb_exit (both read by the inline check), only the slice bound can stop it:
 * - the region has no hook, IRQ-return or stop address among its rows, and no
 *   hook is pending (it only becomes pending in run_one_body's hook turns). A
 *   target outside the region leaves through the dispatch, which ends the turn
 *   exactly like a stop (the instruction is committed in both cases);
 * - no exit request, DMA, halt, invalid mode, completed frame since the slice
 *   started or pending enabled IRQ now. Inside
 *   region code these change only through MMIO writes (rb_exit), device reads
 *   (read_bus_core clears ok), halt_cpu, MSR / SPSR restore, CP15 writes and SWI
 *   (all clear ok); the stitcher keeps the full call after any instruction that
 *   writes the mode or I bit or calls anything else;
 * - no slice yield hint (its spin detector runs at every boundary);
 * - cycle_limit is the clock bound of slice_more: budget, timer deadline, raster
 *   and video edges, which also change only through the paths above. */
static void rb_lean_arm(unsigned cpu){
    IvaliceRegionLean* L=&ivalice_region_lean_v1;
    L->ok=0;
    tight_publish(cpu); /* every arm point is also a tight-prologue publish point */
    if(!rb_lean || slice_yield_flags || !rb_running || !rb_lean_free[rb_running-1u])return;
    if(rb_exit || dma.running_channels || halted[cpu] || rb_hook_pending(cpu) || dev_cpu_bank(g_cpu.cpsr)<0)return;
    if(dev_video_frames()!=slice_frame)return; /* slice_run would end the slice (see rb_continue) */
    if(!(g_cpu.cpsr&0x80u) && ipc.master_enable[cpu] && (ipc.interrupt_flags[cpu]&ipc.interrupt_enable[cpu]))return;
    uint64_t bound=slice_budget;
    if(timer_deadline[cpu]<bound)bound=timer_deadline[cpu];
    if(raster.next_irq_edge<bound)bound=raster.next_irq_edge;
    if(slice_video_edge<bound)bound=slice_video_edge;
    /* slice_now(cpu) < bound, where slice_now is cycles[0]/2 (ARM9) or cycles[1]. */
    L->cycle_limit=cpu?bound:bound>UINT64_MAX/2u?UINT64_MAX:2u*bound;
    /* Tight boundary: its fast path skips runtime_tick, whose own check is clock < g_nds_fast_limit. */
    if(L->cycle_limit>g_nds_fast_limit)L->cycle_limit=g_nds_fast_limit;
    L->ok=1;++rb_lean_arms;
}
/* Enter region r (runnable): the state rb_enter sets once it has decided. */
static void rb_enter_runnable(unsigned cpu,uint32_t r){
    rb_running=r+1u;rb_exit=0;rb_mode_seen=32u;++rb_entries;
    rb_lean_arm(cpu); /* run_one_body has made every turn decision for this instruction */
}
/* Called by run_one_body when the selector chose a row that has region code. */
static int rb_enter(unsigned cpu,unsigned index){
    if(!((rb_cpu_mask>>cpu)&1u)){++rb_refused;return 0;} /* IVALICE_DEV_BLOCKS_CPUS (measurement aid) */
    if(!slice_live){++rb_refused;return 0;} /* the boundary checks are slice_run's */
    const uint32_t r=rb_region_of[cpu][index];
    if(dev_region_stale(&rb_state[r],rb_map_epoch,rb_watch_epoch))rb_validate(r);
    if(!dev_region_runnable(&rb_state[r],rb_map_epoch,rb_watch_epoch)){++rb_refused;return 0;}
    rb_enter_runnable(cpu,r);
    return 1;
}
static int rb_stop(unsigned reason){++rb_stops[reason];return 0;}
/* The boundary decision after the commit in ivalice_block_continue. */
static int rb_continue(unsigned cpu){
    if(rb_exit)return rb_stop(0);
    /* slice_run ends the slice when a frame has completed since it started. That can
     * happen in the device advance of the very turn that entered the region (its first
     * turn), before the first instruction; afterwards only paths that set rb_exit move
     * video time. Without this check a region continued past that frame end (the ARM7,
     * whose vblank IRQ is off, ran one more instruction: walk not bit-identical). */
    if(dev_video_frames()!=slice_frame)return rb_stop(5);
    if(!slice_more(cpu))return rb_stop(1);
    if(dma.running_channels || halted[cpu])return rb_stop(2);
    const uint32_t pc=g_cpu.R[15];const unsigned thumb=(g_cpu.cpsr>>5)&1u;
    if(rb_hook_maybe(cpu,pc,thumb) || (pc==DEV_IRQ_RETURN && !thumb) ||
       (pc==profile->stops[cpu].pc && thumb==profile->stops[cpu].thumb))return rb_stop(3);
    /* dev_cpu_bank depends only on the mode bits: re-check only when they change. */
    if((g_cpu.cpsr&31u)!=rb_mode_seen){if(dev_cpu_bank(g_cpu.cpsr)<0)return rb_stop(3);rb_mode_seen=g_cpu.cpsr&31u;}
    /* ivalice_ipc_irq_line is >0 only if master && (IF & IE); it also validates
     * the whole IPC state, so call it only when that cheap condition holds. */
    if(!(g_cpu.cpsr&0x80u) && ipc.master_enable[cpu] && (ipc.interrupt_flags[cpu]&ipc.interrupt_enable[cpu]) &&
       ivalice_ipc_irq_line(&ipc,cpu)>0)return rb_stop(4);
    block_stopped=0;block_turn_steps=steps;g_nds_unwinding=0;++rb_continued;
    rb_lean_arm(cpu);
    return 1;
}
/* Region code calls this when the next instruction is not in its region, after
 * the boundary already decided to continue: the instruction is committed, so
 * the turn ends here and the ordinary selector takes the next one. */
void ivalice_block_leave(void){block_stopped=1;rb_left=1;++rb_leaves;if(fprof_detail)fprof_edge(rb_running,g_cpu.R[15],(g_cpu.cpsr>>5)&1u);}
/* Region-to-region chaining (IVALICE_DEV_BLOCKS_CHAIN=1; runtime/dev_region_chain.h,
 * docs/DEV_LOG_REGION_CHAINING_20261125.md). run_one_body calls this after a region
 * function returned through ivalice_block_leave: the boundary has committed the
 * instruction and decided that the next ordinary turn runs one, at a PC outside the
 * region. Without chaining that turn is: slice_run's loop (stop, halt, frame, slice
 * bound), then run_one_body (no device advance in a continuation turn, geometry
 * stall, DMA, halt, mode, IRQ return, stop, IRQ entry, the native-routine hooks),
 * selection, the block row and rb_enter. Here every one of those decisions is
 * evaluated now (nothing can change between the leave and that turn: no guest code
 * and no device runs). If all would lead to entering a region that is already
 * validated under the current epochs, the selection's answer is that region's
 * verified row (the same invariant every region boundary relies on), so the state
 * is set exactly as run_one_body and rb_enter set it, and the caller runs that
 * region next. A region that needs (re)validation, any hook, IRQ or slice end goes
 * back to the scheduler. Turn counters (slice_turns, block_calls, rb_entries) count
 * scheduler turns, so a chained entry is counted in rb_chains instead. Inactive with
 * the slice yield hint (slice_more then steps a spin detector once per call) and with
 * IVALICE_DEV_ROW_COUNTS (which counts per turn). */
/* The memo slot of (pc, thumb), filled first when needed: row1 = block row + 1 (0 none) and
 * the other facts of DevChainSlot, all computed in full at the fill. */
static const DevChainSlot* rb_chain_memo(unsigned cpu,uint32_t pc,unsigned thumb){
    DevChainSlot* m=dev_chain_find_n(rb_memo[cpu],rb_memo_bits,pc,thumb);
    if(m)return m;
    ++rb_memo_fills;
    unsigned index=0;const uint32_t row1=block_row(cpu,pc,thumb,&index)?index+1u:0u;
    m=dev_chain_insert_n(rb_memo[cpu],rb_memo_bits,pc,thumb);
    m->row1=row1;
    if(row1){m->region=rb_region_of[cpu][index];m->fn=profile->blocks[cpu].rows[index].fn;m->sel=rb_selected[cpu]?rb_selected[cpu][index]:NULL;}
    if(rb_hook_addr(cpu,pc,thumb))m->key|=4u;
    return m;
}
/* IVALICE_DEV_BLOCKS_CHAIN=check: the slot must hold the full answers. */
static void rb_memo_check(unsigned cpu,uint32_t pc,unsigned thumb,const DevChainSlot* m){
    unsigned k=0;const NdsDispatchEntry* row=block_row(cpu,pc,thumb,&k);
    if(!dev_chain_slot_is(m,pc,thumb) || (row?k+1u:0u)!=m->row1 ||
       (row && (m->region!=rb_region_of[cpu][k] || m->fn!=row->fn || m->sel!=(const void*)rb_selected[cpu][k])) ||
       dev_chain_slot_hook(m)!=(unsigned)(rb_hook_addr(cpu,pc,thumb)!=0))
        dev_fail("region chain: memo differs from the block table");
}
/* The facts that depend on more than the target PC, made in full. */
static void rb_chain_full_facts(unsigned cpu,uint32_t pc,unsigned thumb,DevChainFacts* f){
    f->exit_request=rb_exit!=0;
    f->frame_changed=dev_video_frames()!=slice_frame;
    f->slice_over=!slice_more(cpu); /* pure: the yield hint is off whenever chaining is on */
    f->dma_halt_done=dma.running_channels || halted[cpu] || done[cpu];
    f->mode_invalid=(g_cpu.cpsr&31u)!=rb_mode_seen && dev_cpu_bank(g_cpu.cpsr)<0;
    f->irq_pending=!(g_cpu.cpsr&0x80u) && ipc.master_enable[cpu] && (ipc.interrupt_flags[cpu]&ipc.interrupt_enable[cpu]) &&
                   ivalice_ipc_irq_line(&ipc,cpu)>0;
    f->hook=rb_hook_maybe(cpu,pc,thumb)!=0;
}
/* Lean fast facts. ivalice_region_lean_v1.ok is still the arm of the boundary that
 * just passed (rb_lean_arm, or the lean fast path under it) and nothing ran since.
 * ok=1 promises (see rb_lean_arm): no frame completed, clock below every slice bound
 * (checked at that boundary), no DMA, halt or stop, a valid mode, no pending enabled
 * IRQ and no pending hook; these change only on paths that clear ok or set rb_exit.
 * So only the exit request and the target PC's own facts remain. */
static void rb_chain_lean_facts(const DevChainSlot* m,DevChainFacts* f){
    f->exit_request=rb_exit!=0;
    f->frame_changed=0;f->slice_over=0;f->dma_halt_done=0;f->mode_invalid=0;f->irq_pending=0;
    f->hook=(unsigned char)dev_chain_slot_hook(m); /* rb_hook_maybe = pending (none) || address (rb_hook_addr, memoized) */
}
static void (*rb_chain(unsigned cpu))(void){
    require(steps==block_turn_steps,"native retirement"); /* a leave follows a passed boundary */
    IvaliceRegionLean* L=&ivalice_region_lean_v1;
    const uint32_t pc=g_cpu.R[15];const unsigned thumb=(g_cpu.cpsr>>5)&1u;
    const unsigned lean=L->ok;
    const DevChainSlot* const m=rb_chain_memo(cpu,pc,thumb); /* pure: the memo only remembers answers */
    const uint32_t row1=m->row1;
    const uint32_t r=m->region;
    const unsigned stalled=!cpu && dev_geometry_stalled();
    const unsigned special=(pc==DEV_IRQ_RETURN && !thumb) || (pc==profile->stops[cpu].pc && thumb==profile->stops[cpu].thumb);
    const unsigned runnable=row1 && dev_region_runnable(&rb_state[r],rb_map_epoch,rb_watch_epoch);
    /* Lean go (slow frames 2): with the lean facts, dev_chain_decide's answer is GO exactly
     * when dev_chain_lean_go is 1, so a hop that goes builds no facts. Anything else takes the
     * full path, which also names the reason; =check always takes it and compares. */
    const int go=dev_chain_lean_go(rb_exit!=0,stalled,special,dev_chain_slot_hook(m),row1!=0,runnable);
    if(!(lean && rb_chain_on==1 && go)){
        DevChainFacts f;
        if(lean)rb_chain_lean_facts(m,&f);else rb_chain_full_facts(cpu,pc,thumb,&f);
        f.geometry_stalled=(unsigned char)stalled;
        f.special_pc=(unsigned char)special;
        f.no_row=!row1;
        f.not_runnable=!runnable;
        if(rb_chain_on==2)rb_memo_check(cpu,pc,thumb,m); /* IVALICE_DEV_BLOCKS_CHAIN=check */
        if(rb_chain_on==2 && lean){ /* IVALICE_DEV_BLOCKS_CHAIN=check: the lean facts must equal the full ones */
            DevChainFacts g=f;rb_chain_full_facts(cpu,pc,thumb,&g);++rb_chain_checks;
            if(memcmp(&f,&g,sizeof(f)))dev_fail("region chain: lean facts differ from the full facts");
        }
        const unsigned why=dev_chain_decide(&f);
        if(rb_chain_on==2 && lean && go!=(why==DEV_CHAIN_GO))dev_fail("region chain: lean go differs from the decision");
        if(why!=DEV_CHAIN_GO){++rb_chain_stops[why];return NULL;}
    }
    /* run_one_body: g_runtime_cycles=cycles[cpu] (already equal after the commit),
     * g_nds_unwinding=0, the block state; rb_enter: the region state and lean arm.
     * block_frame: the frame count, which equals slice_frame here. */
    void (*fn)(void)=m->fn;
    g_runtime_cycles=cycles[cpu];g_nds_unwinding=0;
    block_active=1;block_cpu=cpu;block_fn=fn;block_stopped=0;block_turn_steps=steps;block_frame=slice_frame;
    rb_running=r+1u;rb_exit=0;rb_mode_seen=32u;++rb_chains;
    if(lean){
        /* rb_lean_arm's answer without recomputing it: every input except the region's
         * own lean_free flag is covered by the promise above, and so is cycle_limit
         * (budget, timer deadline, raster and video edges move only on those paths). */
        const uint64_t limit_before=L->cycle_limit;
        L->ok=rb_lean_free[r];rb_lean_arms+=L->ok;++rb_chains_lean;
        tight_publish(cpu);
        if(rb_chain_on==2){
            const unsigned char ok=L->ok;rb_lean_arms-=ok;rb_lean_arm(cpu);
            if(L->ok!=ok || (ok && L->cycle_limit!=limit_before))dev_fail("region chain: lean arm differs from rb_lean_arm");
        }
    }else rb_lean_arm(cpu);
    return fn;
}
/* Scheduler turn (run_one_body, after every hook and IRQ decision): the memo slot of pc when
 * the ordinary selection would choose the row its region was validated with and the turn
 * would enter that runnable region; NULL to select as usual. run_one_body then enters the
 * slot's region with the slot's function, exactly as after a selection (rb_enter_runnable).
 * The ordinary path: selection (gen_select or the full selector) gives the first valid row at
 * pc; rb_block_row maps it to the block row at pc; the region code is used when verified[row]
 * is that row's function and rb_enter finds the region runnable. While it is runnable, the
 * watch and the mapping epoch prove that every row the selector compares up to the validated
 * one is unchanged, so the selector's answer is rb_selected[row] (the slot's sel) and its
 * function is verified[row] (rb_validate). The same argument lets rb_chain enter regions
 * without selecting. Active with IVALICE_DEV_BLOCKS_CHAIN (its memo); =check also checks the
 * slot against the tables, selects in full and stops on a difference. */
static const NdsDispatchEntry* rb_block_row(unsigned cpu,const NdsDispatchEntry* selected,uint32_t pc,unsigned thumb,unsigned* index);
static const DevChainSlot* rb_turn_entry(unsigned cpu,uint32_t pc,unsigned thumb,const NdsDispatchEntry** selected){
    if(!profile->blocks[cpu].count || !((rb_cpu_mask>>cpu)&1u) || !slice_live)return NULL;
    const DevChainSlot* const m=rb_chain_memo(cpu,pc,thumb);
    if(!m->row1 || !dev_region_runnable(&rb_state[m->region],rb_map_epoch,rb_watch_epoch))return NULL;
    const NdsDispatchEntry* const s=(const NdsDispatchEntry*)m->sel;
    if(!s)return NULL; /* cannot happen for a runnable region; select as usual */
    if(rb_chain_on==2){
        rb_memo_check(cpu,pc,thumb,m);
        const NdsDispatchEntry* full=NULL;unsigned k=0;
        const DevNativeSelection result=full_select(cpu,pc,thumb,&full);
        const NdsDispatchEntry* row=result==DEV_NATIVE_MATCH?rb_block_row(cpu,full,pc,thumb,&k):NULL;
        if(result!=DEV_NATIVE_MATCH || full!=s || !row || k!=m->row1-1u || profile->blocks[cpu].verified[k]!=full->fn || row->fn!=m->fn ||
           rb_region_of[cpu][k]!=m->region)
            dev_fail("region turn entry differs from the ordinary selection");
        ++rb_turn_checks;
    }
    *selected=s;++rb_turn_entries;return m;
}
static void rb_setup(const DevBootProfile* p){
    const char* option=getenv("IVALICE_DEV_BLOCKS");
    rb_lean=blocks_enabled && option && !strcmp(option,"lean");
    rb_fast=blocks_enabled && option && (!strcmp(option,"fast") || rb_lean);
    require(!rb_fast || slice_ticks,"IVALICE_DEV_BLOCKS=fast/lean requires IVALICE_DEV_NATIVE_SLICE");
    {IvaliceRegionLean* L=&ivalice_region_lean_v1;
     L->ok=0;L->pre_ok=(unsigned char)(rb_lean && !p->memory_trace);L->step_limit=limit;L->continued=0;
     L->steps=&steps;L->thumb_steps=&thumb_steps;L->cycles=cycles;L->trace=trace;}
    ivalice_tight_step_end=0;
    rb_lean_arms=0;free(rb_lean_free);rb_lean_free=NULL;
    {   /* IVALICE_DEV_BLOCKS_CPUS=0|1|0,1 (default both): which CPUs may enter regions. */
#ifdef _MSC_VER
#pragma warning(suppress:4996)
#endif
        const char* cpus=getenv("IVALICE_DEV_BLOCKS_CPUS");
        rb_cpu_mask=!cpus || !*cpus || !strcmp(cpus,"0,1")?3u:!strcmp(cpus,"0")?1u:!strcmp(cpus,"1")?2u:0u;
        require(rb_cpu_mask!=0,"IVALICE_DEV_BLOCKS_CPUS must be 0, 1 or 0,1");
    }
    rb_running=0;rb_exit=0;rb_watch_epoch=rb_map_epoch=0;rb_region_count=0;
    rb_entries=rb_refused=rb_validations=rb_validated_rows=rb_failed=rb_continued=rb_leaves=rb_watch_hits=0;memset(rb_stops,0,sizeof(rb_stops));
    free(rb_regions);rb_regions=NULL;free(rb_state);rb_state=NULL;
    for(unsigned c=0;c<2;++c){free(rb_region_of[c]);rb_region_of[c]=NULL;}
    if(rb_fast){
        if(!rb_watch)rb_watch=(DevBlockWatch*)malloc(sizeof(*rb_watch));
        require(rb_watch!=NULL,"region watch allocation");memset(rb_watch,0,sizeof(*rb_watch));
        unsigned total=0;for(unsigned c=0;c<2;++c)total+=p->blocks[c].count;
        rb_regions=(RbRegion*)calloc(total?total:1,sizeof(*rb_regions));require(rb_regions!=NULL,"region table allocation");
        for(unsigned c=0;c<2;++c){const DevBlockBank* b=&p->blocks[c];
            if(!b->count)continue;
            rb_region_of[c]=(unsigned*)calloc(b->count,sizeof(unsigned));require(rb_region_of[c]!=NULL,"region table allocation");
            for(unsigned i=0;i<b->count;++i){
                if(!i || b->rows[i].fn!=b->rows[i-1].fn){
                    /* A region's rows must be contiguous: its code only knows its own labels. */
                    for(unsigned k=rb_region_count;k-- >0;)
                        if(rb_regions[k].cpu==c && b->rows[rb_regions[k].first].fn==b->rows[i].fn)dev_fail("region rows not contiguous");
                    rb_regions[rb_region_count++]=(RbRegion){c,i,0};
                }
                ++rb_regions[rb_region_count-1].rows;rb_region_of[c][i]=rb_region_count-1;
            }
        }
        rb_state=(DevRegionState*)calloc(rb_region_count?rb_region_count:1,sizeof(*rb_state));require(rb_state!=NULL,"region state allocation");
        rb_lean_free=(unsigned char*)calloc(rb_region_count?rb_region_count:1,1);require(rb_lean_free!=NULL,"region state allocation");
    }
    if(option && *option)fprintf(stderr,"DEV_REGION_BLOCKS requested=%s active=%u lean=%u cpus=%u regions=%u rows=%u,%u\n",option,rb_fast,rb_lean,rb_cpu_mask,rb_region_count,p->blocks[0].count,p->blocks[1].count);
#ifdef _MSC_VER
#pragma warning(suppress:4996) /* getenv; the build flagged this one call despite _CRT_SECURE_NO_WARNINGS */
#endif
    const char* counts=getenv("IVALICE_DEV_ROW_COUNTS");
    rb_counts_path=counts && *counts?counts:NULL;
    for(unsigned c=0;c<2;++c){free(rb_row_counts[c]);rb_row_counts[c]=NULL;
        if(rb_counts_path){rb_row_counts[c]=(unsigned long long*)calloc(p->banks[c].count,sizeof(unsigned long long));require(rb_row_counts[c]!=NULL,"row count allocation");}}
    if(rb_counts_path)fprintf(stderr,"DEV_ROW_COUNTS path=%s\n",rb_counts_path);
    {   /* IVALICE_DEV_BLOCKS_CHAIN=0|1|check (default 0): region-to-region chaining (rb_chain);
         * check also makes the full facts at every lean chain and stops on a difference. */
#ifdef _MSC_VER
#pragma warning(suppress:4996) /* getenv */
#endif
        const char* chain=getenv("IVALICE_DEV_BLOCKS_CHAIN");
        require(!chain || !*chain || !strcmp(chain,"0") || !strcmp(chain,"1") || !strcmp(chain,"check"),"IVALICE_DEV_BLOCKS_CHAIN must be 0, 1 or check");
        rb_chain_on=chain && (!strcmp(chain,"1") || !strcmp(chain,"check")) && rb_fast && !slice_yield_flags && !rb_counts_path?
                    (!strcmp(chain,"check")?2u:1u):0u;
        rb_left=0;rb_chains=rb_chains_lean=rb_chain_checks=rb_turn_entries=rb_turn_checks=0;memset(rb_chain_stops,0,sizeof(rb_chain_stops));
        rb_memo_fills=0;
        {
            const char* bits=getenv("IVALICE_DEV_CHAIN_MEMO_BITS"); /* speed-964: memo size, a pure cache */
            rb_memo_bits=DEV_CHAIN_SET_BITS;
            if(bits && *bits){
                char* end=NULL;const unsigned long v=strtoul(bits,&end,10);
                require(*end==0 && v>=DEV_CHAIN_SET_BITS_MIN && v<=DEV_CHAIN_SET_BITS_MAX,"IVALICE_DEV_CHAIN_MEMO_BITS must be 8 to 16");
                rb_memo_bits=(unsigned)v;
            }
        }
        for(unsigned c=0;c<2;++c){
            require(p->blocks[c].count<(1u<<30)-1u,"region chain memo: too many block rows");
            /* 64-byte aligned, so that each set is one cache line. */
            if(rb_memo_raw[c] && rb_memo_raw_bits[c]!=rb_memo_bits){free(rb_memo_raw[c]);rb_memo_raw[c]=NULL;rb_memo[c]=NULL;}
            if(rb_chain_on && !rb_memo_raw[c]){
                rb_memo_raw[c]=malloc(((size_t)1u<<rb_memo_bits)*sizeof(DevChainSet)+64u);
                rb_memo_raw_bits[c]=rb_memo_bits;
                require(rb_memo_raw[c]!=NULL,"region chain memo allocation");
                rb_memo[c]=(DevChainSet*)(((uintptr_t)rb_memo_raw[c]+63u)&~(uintptr_t)63u);
            }
            if(rb_memo[c])memset(rb_memo[c],0,((size_t)1u<<rb_memo_bits)*sizeof(DevChainSet));
            free((void*)rb_selected[c]);rb_selected[c]=NULL;
            if(rb_chain_on && p->blocks[c].count){
                rb_selected[c]=(const NdsDispatchEntry**)calloc(p->blocks[c].count,sizeof(*rb_selected[c]));
                require(rb_selected[c]!=NULL,"region selection record allocation");
            }
        }
        if(chain && *chain)fprintf(stderr,"DEV_REGION_CHAIN requested=%s active=%u (needs IVALICE_DEV_BLOCKS=fast or lean, no slice yield hint, no row counts)\n",chain,rb_chain_on);
    }
    rb_frame_log_open();
    rb_slice_log_open();
    /* IVALICE_DEV_BLOCK_ROW_MAP=1: for each bank row, the block row block_row() would
     * find for its address and mode, computed once here with block_row itself.
     * =check also runs the search on every lookup and stops on any difference. */
    for(unsigned c=0;c<2;++c){free(rb_block_of[c]);rb_block_of[c]=NULL;}
    rb_block_check=0;rb_block_checks=0;
#ifdef _MSC_VER
#pragma warning(suppress:4996) /* getenv */
#endif
    const char* map=getenv("IVALICE_DEV_BLOCK_ROW_MAP");
    if(map && *map){
        require(!strcmp(map,"1") || !strcmp(map,"0") || !strcmp(map,"check"),"IVALICE_DEV_BLOCK_ROW_MAP must be 0, 1 or check");
        rb_block_check=!strcmp(map,"check");
        unsigned mapped=0;
        if(strcmp(map,"0") && blocks_enabled)for(unsigned c=0;c<2;++c){
            const DevNativeBank* bank=&p->banks[c];
            if(!p->blocks[c].count || !bank->count)continue;
            rb_block_of[c]=(uint32_t*)malloc(bank->count*sizeof(uint32_t));require(rb_block_of[c]!=NULL,"block row map allocation");
            for(unsigned i=0;i<bank->count;++i){unsigned index=0;
                rb_block_of[c][i]=block_row(c,bank->entries[i].addr,bank->entries[i].thumb,&index)?index:UINT32_MAX;mapped+=rb_block_of[c][i]!=UINT32_MAX;}
        }
        fprintf(stderr,"DEV_BLOCK_ROW_MAP requested=%s active=%u mapped_rows=%u\n",map,rb_block_of[0] || rb_block_of[1],mapped);
    }
}
/* The block row for a selected bank row: the table when present, else the search. */
static const NdsDispatchEntry* rb_block_row(unsigned cpu,const NdsDispatchEntry* selected,uint32_t pc,unsigned thumb,unsigned* index){
    if(rb_block_of[cpu] && selected->addr==pc && selected->thumb==thumb){
        const uint32_t m=rb_block_of[cpu][selected-profile->banks[cpu].entries];
        if(rb_block_check){unsigned k=0;const NdsDispatchEntry* row=block_row(cpu,pc,thumb,&k);++rb_block_checks;
            if(row!=(m==UINT32_MAX?NULL:&profile->blocks[cpu].rows[m]) || (row && k!=m))dev_fail("block row map differs from block_row");}
        if(m==UINT32_MAX)return NULL;
        *index=m;return &profile->blocks[cpu].rows[m];
    }
    return block_row(cpu,pc,thumb,index);
}
static void rb_count(unsigned cpu,const NdsDispatchEntry* e){++rb_row_counts[cpu][e-profile->banks[cpu].entries];}
/* IVALICE_DEV_FRAME_LOG=<file> (diagnostic, read-only): one line per completed
 * frame, written by the host loop between turns/slices: frame, instructions and
 * clocks of both CPUs, geometry stall and halt ticks. Two runs that should be
 * identical can be diffed to find the first frame where they part. */
/* The frozen private build flags getenv/fopen (C4996) here despite
 * _CRT_SECURE_NO_WARNINGS, and a one-line suppress does not cover a call inside
 * an if block, so the two diagnostic openers disable it as a whole. */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable:4996)
#endif
static FILE* rb_frame_log;
static uint64_t rb_frame_logged;
static void rb_frame_log_open(void){
    const char* path=getenv("IVALICE_DEV_FRAME_LOG");
    if(rb_frame_log){fclose(rb_frame_log);rb_frame_log=NULL;}
    rb_frame_logged=0;
    if(path && *path){rb_frame_log=fopen(path,"w");require(rb_frame_log!=NULL,"frame log unwritable");}
}
/* IVALICE_DEV_SLICE_LOG=<file>:<first frame>:<last frame> (diagnostic, read-only):
 * one line per native slice inside the frame window: frame, CPU, start and end
 * clock (system ticks), both CPUs' instruction counts, end reason, last path. */
static FILE* rb_slice_log;
static uint64_t rb_slice_first,rb_slice_last;
static void rb_slice_log_open(void){
    if(rb_slice_log){fclose(rb_slice_log);rb_slice_log=NULL;}
    const char* spec=getenv("IVALICE_DEV_SLICE_LOG");
    if(!spec || !*spec)return;
    char path[1024];const char* colon=strrchr(spec,':');const char* colon2=NULL;
    for(const char* s=spec;colon && s<colon;++s)if(*s==':' && s>spec+1)colon2=s; /* skip a drive letter */
    require(colon && colon2 && (size_t)(colon2-spec)<sizeof(path),"IVALICE_DEV_SLICE_LOG must be file:first:last");
    memcpy(path,spec,(size_t)(colon2-spec));path[colon2-spec]=0;
    rb_slice_first=strtoull(colon2+1,NULL,10);rb_slice_last=strtoull(colon+1,NULL,10);
    rb_slice_log=fopen(path,"w");require(rb_slice_log!=NULL,"slice log unwritable");
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif
static void rb_slice_log_line(unsigned cpu,uint64_t start,unsigned reason,unsigned path){
    const uint64_t frame=dev_video_frames();
    if(frame<rb_slice_first || frame>rb_slice_last)return;
    fprintf(rb_slice_log,"%llu %u %llu %llu %llu %llu %u %u\n",(unsigned long long)frame,cpu,(unsigned long long)start,
            (unsigned long long)(cpu?cycles[1]:cycles[0]/2),(unsigned long long)g_insn_count[0],(unsigned long long)g_insn_count[1],reason,path);
}
static void rb_frame_log_step(void){
    const uint64_t frame=dev_video_frames();
    if(frame==rb_frame_logged)return;
    rb_frame_logged=frame;
    fprintf(rb_frame_log,"%llu %llu %llu %llu %llu %llu %llu %llu\n",(unsigned long long)frame,
            (unsigned long long)g_insn_count[0],(unsigned long long)g_insn_count[1],cycles[0],cycles[1],
            geometry_stall_ticks,halt_ticks[0],halt_ticks[1]);
}
static void rb_report(void){
    if(rb_fast)fprintf(stderr,"DEV_REGION_BLOCKS regions=%u entries=%llu refused=%llu validations=%llu validated_rows=%llu failed=%llu continued=%llu leaves=%llu watch_hits=%llu stops=exit:%llu,slice:%llu,dma_halt:%llu,pc:%llu,irq:%llu,frame:%llu map_epoch=%u watch_epoch=%u\n",
        rb_region_count,rb_entries,rb_refused,rb_validations,rb_validated_rows,rb_failed,rb_continued,rb_leaves,rb_watch_hits,
        rb_stops[0],rb_stops[1],rb_stops[2],rb_stops[3],rb_stops[4],rb_stops[5],rb_map_epoch,rb_watch_epoch);
    if(rb_lean)fprintf(stderr,"DEV_REGION_LEAN arms=%llu fast_continued=%llu\n",rb_lean_arms,ivalice_region_lean_v1.continued);
    if(rb_chain_on)fprintf(stderr,"DEV_REGION_CHAIN mode=%s chains=%llu lean_chains=%llu checks=%llu leaves=%llu stops=exit:%llu,frame:%llu,slice:%llu,dma_halt:%llu,stall:%llu,mode:%llu,pc:%llu,irq:%llu,hook:%llu,no_row:%llu,not_runnable:%llu\n",
        rb_chain_on==2?"check":"1",rb_chains,rb_chains_lean,rb_chain_checks,rb_leaves,rb_chain_stops[DEV_CHAIN_EXIT],rb_chain_stops[DEV_CHAIN_FRAME],rb_chain_stops[DEV_CHAIN_SLICE],rb_chain_stops[DEV_CHAIN_DMA_HALT],
        rb_chain_stops[DEV_CHAIN_STALL],rb_chain_stops[DEV_CHAIN_MODE],rb_chain_stops[DEV_CHAIN_PC],rb_chain_stops[DEV_CHAIN_IRQ],rb_chain_stops[DEV_CHAIN_HOOK],
        rb_chain_stops[DEV_CHAIN_NO_ROW],rb_chain_stops[DEV_CHAIN_NOT_RUNNABLE]);
    if(rb_chain_on)fprintf(stderr,"DEV_REGION_TURN_ENTRY entries=%llu checks=%llu memo_fills=%llu memo_bits=%u\n",rb_turn_entries,rb_turn_checks,rb_memo_fills,rb_memo_bits);
    if(rb_frame_log){fclose(rb_frame_log);rb_frame_log=NULL;}
    if(rb_slice_log){fclose(rb_slice_log);rb_slice_log=NULL;}
    if(rb_block_check)fprintf(stderr,"DEV_BLOCK_ROW_MAP checks=%llu mismatches=0\n",rb_block_checks);
    if(!rb_counts_path || !profile)return;
    FILE* out=fopen(rb_counts_path,"w");
    if(!out){fprintf(stderr,"DEV_ROW_COUNTS unwritable path=%s\n",rb_counts_path);rb_counts_path=NULL;return;}
    unsigned long long rows=0,total=0;
    for(unsigned c=0;c<2;++c){const DevNativeBank* bank=&profile->banks[c];
        if(!rb_row_counts[c])continue;
        for(unsigned i=0,version=0;i<bank->count;++i){
            const NdsDispatchEntry* e=&bank->entries[i];
            version=i && bank->entries[i-1].addr==e->addr && bank->entries[i-1].thumb==e->thumb?version+1:0;
            if(!rb_row_counts[c][i])continue;
            const NdsStaticValidation* v=e->validation;uint32_t fnv=2166136261u;
            if(v && v->expected)for(unsigned k=0;k<v->size;++k)fnv=(fnv^v->expected[k])*16777619u;
            fprintf(out,"%u %08x %u %llu %u %08x %u %u %08x\n",c,e->addr,e->thumb,rb_row_counts[c][i],version,
                    v?v->addr:0u,v?v->size:0u,v?v->dependency_count:0u,fnv);
            ++rows;total+=rb_row_counts[c][i];
        }
    }
    fclose(out);
    fprintf(stderr,"DEV_ROW_COUNTS rows=%llu instructions=%llu path=%s\n",rows,total,rb_counts_path);
    rb_counts_path=NULL; /* write once (dev_fail may follow the normal end) */
}
