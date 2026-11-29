/* Per-frame host-time profile with region blocks on (diagnostic only).
 * Included once by ivalice_dev_boot.c, after dev_region_blocks.inc and before slice_run.
 * Sections and clock: dev_frame_profile.h. Use: docs/DEV_LOG_BLOCKS_ON_PROFILE_20261125.md.
 *
 * IVALICE_DEV_FRAME_PROFILE=<prefix> (needs IVALICE_DEV_NATIVE_SLICE) writes
 *   <prefix>.frames.csv  one row per guest frame: host ticks per section and counters;
 *   <prefix>.slices.bin  per frame, host ticks of the slices grouped by the slice's
 *                        start PC granule: little-endian uint32 records
 *                        frame, key, ticks, slices, turns, instructions
 *                        key = cpu<<31 | kind<<29 | (pc>>shift), kind 0 run, 1 irq, 2 halt;
 *                        key 0x1FFFFFFF in the low bits = table overflow ("other");
 *   <prefix>.meta.txt    tick rate (calibrated against the run's own clock), shift, totals.
 * IVALICE_DEV_FRAME_PROFILE_SHIFT=<3..12> sets the granule (default 6: 64 bytes).
 * IVALICE_DEV_FRAME_PROFILE_DETAIL=LO-HI (decimal guest frames) adds, while the frame
 * counter is in [LO, HI]:
 *   <prefix>.edges.txt   every region leave (next instruction outside the running
 *                        region) counted by "from_region target_pc thumb count";
 *   turn phases          every 16th ARM9 continuation turn timed in three phases
 *                        (checks and native hooks before selection; selection, row
 *                        lookup and region entry; the native/region function itself),
 *                        reported in meta and on stderr.
 *
 * A frame row covers host time from the end of the slice in which the guest frame
 * counter last changed to the end of the slice in which it changes again; the row's
 * `frame` is the new counter value (the same numbering as DEV_PERF_FRAMES). The
 * profiler's own file writes happen between frames and are only counted in meta.
 * Nothing here writes guest state, clocks or devices. */
#define FPROF_SLOTS 16384u
#define FPROF_OTHER 0x1FFFFFFFu
typedef struct FprofSlot {uint32_t key,gen;uint64_t ticks;uint32_t slices,turns;uint64_t insns;} FprofSlot;
static FprofSlot* fprof_slots;
static uint16_t* fprof_used;
static unsigned fprof_used_count,fprof_shift;
static uint32_t fprof_gen;
static FILE *fprof_csv,*fprof_bin;
static char* fprof_prefix;
static uint64_t fprof_frame,fprof_frame_start,fprof_last_end,fprof_tsc0,fprof_io,fprof_frames_written;
static double fprof_sec0;
static uint64_t fprof_base[DEV_FPROF_COUNT];
static unsigned long long fprof_slices[2],fprof_turns[2],fprof_insns[2],fprof_overflow;
/* Counter snapshots at the frame start. */
static unsigned long long fprof_irq0[2],fprof_rb0[10],fprof_halt0,fprof_dma0[2];
/* Detail mode: frame range, leave edges, sampled turn phases [no block, block]. */
static uint64_t fprof_detail_lo,fprof_detail_hi;
typedef struct FprofEdge {uint64_t key,count;} FprofEdge;
#define FPROF_EDGES 65536u
static FprofEdge* fprof_edges;
static unsigned long long fprof_edge_overflow,fprof_edge_total;
static unsigned long long fprof_turns_n[2],fprof_turns_insns[2];
static uint64_t fprof_turns_pre[2],fprof_turns_select[2],fprof_turns_fn[2];
static void fprof_edge(uint32_t region,uint32_t pc,unsigned thumb){
    const uint64_t key=((uint64_t)region<<33)|((uint64_t)pc<<1)|thumb;
    uint32_t h=(uint32_t)((key*0x9E3779B97F4A7C15ull)>>48);++fprof_edge_total;
    for(unsigned probe=0;probe<64u;++probe,h=(h+1u)&(FPROF_EDGES-1u)){
        FprofEdge* e=&fprof_edges[h];
        if(e->key==key){++e->count;return;}
        if(!e->key){e->key=key;e->count=1;return;}
    }
    ++fprof_edge_overflow;
}
static void fprof_turn(uint64_t t0,uint64_t t1,uint64_t t2,uint64_t t3,unsigned block,unsigned long long insns){
    if(!t1)return; /* a hook path skipped the selection mark */
    ++fprof_turns_n[block];fprof_turns_pre[block]+=t1-t0;fprof_turns_select[block]+=t2-t1;fprof_turns_fn[block]+=t3-t2;fprof_turns_insns[block]+=insns;
}
static FILE* fprof_open(const char* suffix,const char* mode){
    const size_t n=strlen(fprof_prefix)+strlen(suffix)+1;char* path=(char*)malloc(n);require(path!=NULL,"frame profile path");
    snprintf(path,n,"%s%s",fprof_prefix,suffix);FILE* f=fopen(path,mode);
    if(!f)fprintf(stderr,"DEV_FRAME_PROFILE unwritable path=%s\n",path);
    free(path);return f;
}
static void fprof_rb_now(unsigned long long out[10]){
    out[0]=rb_entries;out[1]=rb_entries+rb_continued+ivalice_region_lean_v1.continued; /* region instructions */
    out[2]=rb_validations;out[3]=rb_validated_rows;out[4]=rb_watch_hits;
    out[5]=rb_leaves;out[6]=rb_stops[0];out[7]=rb_stops[1];out[8]=rb_stops[3];out[9]=rb_chains;
}
static void fprof_snapshot(void){
    for(unsigned c=0;c<2;++c){fprof_irq0[c]=irq_entries[c];fprof_dma0[c]=dma.units[c];fprof_slices[c]=fprof_turns[c]=fprof_insns[c]=0;}
    fprof_rb_now(fprof_rb0);fprof_halt0=slice_halt_hops;
}
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable:4996) /* getenv, fopen */
#endif
static void fprof_setup(void){
    const char* prefix=getenv("IVALICE_DEV_FRAME_PROFILE");
    dev_fprof.on=0;dev_fprof.carved=0;memset(dev_fprof.ticks,0,sizeof(dev_fprof.ticks));
    free(fprof_prefix);fprof_prefix=NULL;fprof_audio_seen=0;
    if(!prefix || !*prefix)return;
    require(slice_ticks,"IVALICE_DEV_FRAME_PROFILE needs IVALICE_DEV_NATIVE_SLICE");
    const char* shift=getenv("IVALICE_DEV_FRAME_PROFILE_SHIFT");fprof_shift=shift && *shift?(unsigned)strtoul(shift,NULL,10):6u;
    require(fprof_shift>=3 && fprof_shift<=12,"IVALICE_DEV_FRAME_PROFILE_SHIFT must be 3..12");
    {const size_t n=strlen(prefix)+1;fprof_prefix=(char*)malloc(n);require(fprof_prefix!=NULL,"frame profile path");memcpy(fprof_prefix,prefix,n);}
    fprof_csv=fprof_open(".frames.csv","w");fprof_bin=fprof_open(".slices.bin","wb");
    require(fprof_csv && fprof_bin,"IVALICE_DEV_FRAME_PROFILE files unwritable");
    if(!fprof_slots)fprof_slots=(FprofSlot*)calloc(FPROF_SLOTS,sizeof(*fprof_slots));
    if(!fprof_used)fprof_used=(uint16_t*)calloc(FPROF_SLOTS,sizeof(*fprof_used));
    require(fprof_slots && fprof_used,"frame profile allocation");
    memset(fprof_slots,0,FPROF_SLOTS*sizeof(*fprof_slots));fprof_gen=1;fprof_used_count=0;fprof_overflow=0;
    fprintf(fprof_csv,"frame,ticks,arm9_run,arm9_irq,arm9_halt,arm7_run,arm7_irq,arm7_halt,device9,device7,geometry,render2d,render3d,audio,gx_mmio,outside,"
        "slices9,slices7,turns9,turns7,insns9,insns7,irq9,irq7,dma9,dma7,rb_entries,region_insns,rb_validations,rb_validated_rows,rb_watch_hits,"
        "rb_leaves,rb_exits,rb_slice_stops,rb_pc_stops,halt_hops,rb_chains\n");
    {   const char* range=getenv("IVALICE_DEV_FRAME_PROFILE_DETAIL");fprof_detail_lo=1;fprof_detail_hi=0;
        if(range && *range){char* end;fprof_detail_lo=strtoull(range,&end,10);require(*end=='-',"IVALICE_DEV_FRAME_PROFILE_DETAIL must be LO-HI");
            fprof_detail_hi=strtoull(end+1,&end,10);require(!*end && fprof_detail_lo<=fprof_detail_hi,"IVALICE_DEV_FRAME_PROFILE_DETAIL must be LO-HI");
            if(!fprof_edges)fprof_edges=(FprofEdge*)calloc(FPROF_EDGES,sizeof(*fprof_edges));
            require(fprof_edges!=NULL,"frame profile allocation");memset(fprof_edges,0,FPROF_EDGES*sizeof(*fprof_edges));}
        fprof_edge_overflow=fprof_edge_total=0;memset(fprof_turns_n,0,sizeof(fprof_turns_n));memset(fprof_turns_insns,0,sizeof(fprof_turns_insns));
        memset(fprof_turns_pre,0,sizeof(fprof_turns_pre));memset(fprof_turns_select,0,sizeof(fprof_turns_select));memset(fprof_turns_fn,0,sizeof(fprof_turns_fn));
    }
    fprof_frame=dev_video_frames();fprof_io=fprof_frames_written=0;memset(fprof_base,0,sizeof(fprof_base));fprof_snapshot();
    fprof_sec0=dev_elapsed_seconds();fprof_tsc0=fprof_frame_start=fprof_last_end=dev_fprof_now();
    dev_fprof.on=1;
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif
static void fprof_write_frame(uint64_t end,uint64_t frame){
    const uint64_t io_start=dev_fprof_now();
    fprintf(fprof_csv,"%llu,%llu",(unsigned long long)frame,(unsigned long long)(end-fprof_frame_start));
    for(unsigned s=0;s<DEV_FPROF_COUNT;++s){fprintf(fprof_csv,",%llu",(unsigned long long)(dev_fprof.ticks[s]-fprof_base[s]));fprof_base[s]=dev_fprof.ticks[s];}
    unsigned long long rb[10];fprof_rb_now(rb);
    fprintf(fprof_csv,",%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu",fprof_slices[0],fprof_slices[1],fprof_turns[0],fprof_turns[1],fprof_insns[0],fprof_insns[1],
        irq_entries[0]-fprof_irq0[0],irq_entries[1]-fprof_irq0[1],(unsigned long long)(dma.units[0]-fprof_dma0[0]),(unsigned long long)(dma.units[1]-fprof_dma0[1]));
    for(unsigned i=0;i<9;++i)fprintf(fprof_csv,",%llu",rb[i]-fprof_rb0[i]);
    fprintf(fprof_csv,",%llu,%llu\n",slice_halt_hops-fprof_halt0,rb[9]-fprof_rb0[9]);
    for(unsigned i=0;i<fprof_used_count;++i){
        const FprofSlot* s=&fprof_slots[fprof_used[i]];
        const uint32_t rec[6]={(uint32_t)frame,s->key,s->ticks>UINT32_MAX?UINT32_MAX:(uint32_t)s->ticks,s->slices,s->turns,s->insns>UINT32_MAX?UINT32_MAX:(uint32_t)s->insns};
        fwrite(rec,sizeof(rec),1,fprof_bin);
    }
    ++fprof_gen;fprof_used_count=0;++fprof_frames_written;fprof_snapshot();
    const uint64_t io_end=dev_fprof_now();fprof_io+=io_end-io_start;
    /* The next frame starts after the writes, so its sections still add up to its ticks. */
    fprof_frame_start=fprof_last_end=io_end;
}
static void fprof_count(uint32_t key,uint64_t ticks,unsigned long long turns,unsigned long long insns){
    uint32_t h=(key*2654435761u)>>18; /* 14 bits: FPROF_SLOTS */
    for(;;){
        FprofSlot* s=&fprof_slots[h];
        if(s->gen!=fprof_gen){
            /* New key: keep room for the two "other" keys once the table is three quarters full. */
            if(fprof_used_count>=FPROF_SLOTS*3u/4u && (key&FPROF_OTHER)!=FPROF_OTHER){++fprof_overflow;key=(key&0x80000000u)|FPROF_OTHER;h=(key*2654435761u)>>18;continue;}
            s->key=key;s->gen=fprof_gen;s->ticks=0;s->slices=s->turns=0;s->insns=0;fprof_used[fprof_used_count++]=(uint16_t)h;
        }
        if(s->key==key){s->ticks+=ticks;++s->slices;s->turns+=(uint32_t)turns;s->insns+=insns;return;}
        h=(h+1u)&(FPROF_SLOTS-1u);
    }
}
static unsigned slice_run_body(unsigned cpu,int reuse_context);
static unsigned fprof_slice(unsigned cpu,int reuse_context){
    const uint64_t start=dev_fprof_now();
    dev_fprof.ticks[DEV_FPROF_OUTSIDE]+=start-fprof_last_end;
    const ArmCpuState* ctx=reuse_context?&g_cpu:&contexts[cpu];
    const uint32_t pc=ctx->R[15],mode=ctx->cpsr&31u;const unsigned was_halted=halted[cpu];
    const unsigned long long turns0=slice_turns,steps0=steps;const uint64_t carved0=dev_fprof.carved;
    const unsigned path=slice_run_body(cpu,reuse_context);
    const uint64_t end=dev_fprof_now(),span=end-start,inner=dev_fprof.carved-carved0,own=span>inner?span-inner:0;
    const unsigned long long turns=slice_turns-turns0,insns=steps-steps0;
    const unsigned kind=was_halted && turns==1?2u:mode==0x12u?1u:0u;
    dev_fprof.ticks[cpu*3u+kind]+=own;dev_fprof.carved+=own;fprof_last_end=end;
    fprof_slices[cpu]+=1;fprof_turns[cpu]+=turns;fprof_insns[cpu]+=insns;
    fprof_count((cpu?0x80000000u:0u)|(kind<<29)|((pc>>fprof_shift)&FPROF_OTHER),own,turns,insns);
    const uint64_t frame=dev_video_frames();
    if(frame!=fprof_frame){fprof_write_frame(end,frame);fprof_frame=frame;fprof_detail=frame>=fprof_detail_lo && frame<=fprof_detail_hi;}
    return path;
}
/* Called from slice_report (normal end and dev_fail): last partial frame, meta, summary. */
static void fprof_finish(void){
    if(!dev_fprof.on)return;
    const uint64_t now=dev_fprof_now();
    dev_fprof.ticks[DEV_FPROF_OUTSIDE]+=now-fprof_last_end;fprof_last_end=now;
    fprof_write_frame(now,dev_video_frames()+1u); /* partial: labeled one past the last completed frame */
    const double seconds=dev_elapsed_seconds()-fprof_sec0;const uint64_t ticks=dev_fprof_now()-fprof_tsc0;
    const double hz=seconds>0?(double)ticks/seconds:0;
    static const char* names[DEV_FPROF_COUNT]={"arm9_run","arm9_irq","arm9_halt","arm7_run","arm7_irq","arm7_halt","device9","device7",
        "geometry","render2d","render3d","audio","gx_mmio","outside"};
    FILE* meta=fprof_open(".meta.txt","w");
    fprintf(stderr,"DEV_FRAME_PROFILE prefix=%s frames=%llu tick_hz=%.0f shift=%u overflow=%llu io_seconds=%.3f seconds=%.3f",
        fprof_prefix,(unsigned long long)fprof_frames_written,hz,fprof_shift,fprof_overflow,hz>0?fprof_io/hz:0,seconds);
    if(meta)fprintf(meta,"tick_hz=%.0f\nshift=%u\nframes=%llu\noverflow=%llu\nio_seconds=%.6f\nseconds=%.6f\n",hz,fprof_shift,
        (unsigned long long)fprof_frames_written,fprof_overflow,hz>0?fprof_io/hz:0,seconds);
    for(unsigned s=0;s<DEV_FPROF_COUNT;++s){
        const double sec=hz>0?dev_fprof.ticks[s]/hz:0;
        fprintf(stderr," %s=%.3f",names[s],sec);if(meta)fprintf(meta,"%s=%.6f\n",names[s],sec);
    }
    fprintf(stderr," (host seconds)\n");
    if(fprof_detail_lo<=fprof_detail_hi){
        for(unsigned b=0;b<2;++b){
            const double n=fprof_turns_n[b]?(double)fprof_turns_n[b]:1,k=hz>0?1e9/hz:0;
            fprintf(stderr,"DEV_FRAME_PROFILE_TURNS frames=%llu-%llu kind=%s sampled=%llu ns_per_turn=pre:%.1f,select:%.1f,fn:%.1f insns_per_turn=%.2f\n",
                (unsigned long long)fprof_detail_lo,(unsigned long long)fprof_detail_hi,b?"region":"row",fprof_turns_n[b],
                fprof_turns_pre[b]*k/n,fprof_turns_select[b]*k/n,fprof_turns_fn[b]*k/n,fprof_turns_insns[b]/n);
            if(meta)fprintf(meta,"turns_%s=sampled:%llu,pre_ns:%.2f,select_ns:%.2f,fn_ns:%.2f,insns:%.3f\n",b?"region":"row",fprof_turns_n[b],
                fprof_turns_pre[b]*k/n,fprof_turns_select[b]*k/n,fprof_turns_fn[b]*k/n,fprof_turns_insns[b]/n);
        }
        FILE* edges=fprof_open(".edges.txt","w");
        if(edges){
            for(unsigned i=0;i<FPROF_EDGES;++i)if(fprof_edges[i].key)
                fprintf(edges,"%u %08x %u %llu\n",(unsigned)(fprof_edges[i].key>>33)-1u,(unsigned)((fprof_edges[i].key>>1)&0xFFFFFFFFu),
                    (unsigned)(fprof_edges[i].key&1u),(unsigned long long)fprof_edges[i].count);
            fclose(edges);
        }
        fprintf(stderr,"DEV_FRAME_PROFILE_EDGES leaves=%llu overflow=%llu\n",fprof_edge_total,fprof_edge_overflow);
        if(meta)fprintf(meta,"edges=%llu\nedge_overflow=%llu\n",fprof_edge_total,fprof_edge_overflow);
    }
    fprof_detail=0;
    if(meta)fclose(meta);
    fclose(fprof_csv);fclose(fprof_bin);fprof_csv=fprof_bin=NULL;dev_fprof.on=0;
}
