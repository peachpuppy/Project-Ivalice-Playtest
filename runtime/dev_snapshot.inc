/* ===== Developer snapshots (dev_snapshot.h, docs/DEV_SNAPSHOTS.md) =====
 * Included by ivalice_dev_boot.c after every other runtime part, so it sees all
 * of the runtime's own state. Off unless one of these is set:
 *   IVALICE_DEV_SNAPSHOT_AT=F[,F...]  write a snapshot when frame F completes
 *   IVALICE_DEV_SNAPSHOT_OUT=PATH     file to write ({frame} = the frame; needed for >1 frame)
 *   IVALICE_DEV_SNAPSHOT_STOP=1       stop the run after the last snapshot
 *   IVALICE_DEV_RESUME_FROM=PATH      load a snapshot before the first turn
 * A snapshot is taken in the main loop between two scheduler turns, at the first
 * turn boundary after frame F's VBlank (the same boundary the input replay and
 * frame captures use), so taking one changes nothing in the run.
 *
 * File: "IVSNAP01", u32 version, u32 optional display hint, u64 layout fingerprint, then sections
 * [u16 name length][name][u64 size][bytes] in walk order, then a u64 FNV-1a of
 * everything before it. The same image is the player's F5/F8 save state (end). */
#include "dev_snapshot.h"
#include "dev_snapshot_lean.h"
#include "dev_replace_file.h"
#include "dev_state_refusal.h"
#include "dev_save.h"
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable:4996) /* getenv, fopen (see dev_frame_profile.inc) */
#endif
#define DEV_SNAP_VERSION 2u /* 2: layout fingerprint in the header */
/* layout: FNV-1a of every section name and fixed size in walk order, plus the contents of the
 * few sections that must match (build identity, 3D width, save setup, replay length). Equal
 * fingerprints mean the file loads into this build; checked before anything is changed. */
typedef struct DevSnapFile {DevSnap base;uint8_t* data;size_t size,capacity,at;uint64_t layout;} DevSnapFile;
static void snap_need(DevSnapFile* f,size_t more){
    if(f->size+more<=f->capacity)return;
    size_t next=f->capacity?f->capacity:(size_t)1<<24;while(next<f->size+more)next*=2;
    uint8_t* grown=(uint8_t*)realloc(f->data,next);require(grown!=NULL,"snapshot: out of memory");f->data=grown;f->capacity=next;
}
static void snap_put(DevSnapFile* f,const void* bytes,size_t n){snap_need(f,n);if(n)memcpy(f->data+f->size,bytes,n);f->size+=n;}
static const uint8_t* snap_take(DevSnapFile* f,size_t n){require(f->at<=f->size && n<=f->size-f->at,"snapshot: file is truncated");const uint8_t* p=f->data+f->at;f->at+=n;return p;}
/* Writes or reads one section header; on load returns the stored size after checking the name. */
static size_t snap_section(DevSnapFile* f,const char* name,size_t size){
    const size_t length=strlen(name);require(length<65536,"snapshot: section name too long");
    if(f->base.saving){uint16_t n=(uint16_t)length;uint64_t s=size;snap_put(f,&n,2);snap_put(f,name,length);snap_put(f,&s,8);return size;}
    uint16_t n;memcpy(&n,snap_take(f,2),2);const uint8_t* stored=snap_take(f,n);uint64_t s;memcpy(&s,snap_take(f,8),8);
    if(n!=length || memcmp(stored,name,length)){
        fprintf(stderr,"DEV_SNAPSHOT_MISMATCH expected=%s found=%.*s\n",name,(int)n,(const char*)stored);
        dev_fail("snapshot: written by a different build (section order differs)");
    }
    return (size_t)s;
}
static void snap_mix(DevSnapFile* f,const void* bytes,size_t n){
    const uint8_t* p=(const uint8_t*)bytes;for(size_t i=0;i<n;++i){f->layout^=p[i];f->layout*=1099511628211ull;}
}
static int snap_identity(const char* name){
    return !strcmp(name,"build") || !strcmp(name,"width") || !strcmp(name,"has_save") || !strcmp(name,"has_file") || !strcmp(name,"count");
}
static void snap_blob(DevSnap* s,const char* name,void* data,size_t size){
    DevSnapFile* f=(DevSnapFile*)s;const size_t stored=snap_section(f,name,size);
    if(s->saving){
        const uint64_t n=size;snap_mix(f,name,strlen(name)+1);snap_mix(f,&n,8);if(snap_identity(name))snap_mix(f,data,size);
        snap_put(f,data,size);return;
    }
    if(stored!=size){fprintf(stderr,"DEV_SNAPSHOT_MISMATCH section=%s size=%llu expected=%llu\n",name,(unsigned long long)stored,(unsigned long long)size);
        dev_fail("snapshot: written by a different build (section size differs)");}
    memcpy(data,snap_take(f,size),size);
}
static size_t snap_vblob(DevSnap* s,const char* name,const void* data,size_t size,const void** loaded){
    DevSnapFile* f=(DevSnapFile*)s;const size_t stored=snap_section(f,name,size);
    if(s->saving){snap_mix(f,name,strlen(name)+1);snap_put(f,data,size);if(loaded)*loaded=data;return size;}
    const uint8_t* p=snap_take(f,stored);if(loaded)*loaded=p;return stored;
}
static void snap_fail(const char* why){dev_fail(why);}
static uint64_t snap_hash(const uint8_t* p,size_t n){uint64_t h=1469598103934665603ull;for(size_t i=0;i<n;++i){h^=p[i];h*=1099511628211ull;}return h;}

/* Behaviour switches recorded beside the state. A resume with different ones is allowed
 * (for example a check mode), but it is reported, since some switches change the schedule. */
static const char* const snap_switch_names[]={
    "IVALICE_DEV_NATIVE_SLICE","IVALICE_DEV_NATIVE_SLICE_HALT","IVALICE_DEV_NATIVE_SLICE_YIELD","IVALICE_DEV_NATIVE_GEN",
    "IVALICE_DEV_NATIVE_CARD","IVALICE_DEV_NATIVE_CARD_LONG","IVALICE_DEV_NATIVE_SEARCH","IVALICE_DEV_NATIVE_MATH",
    "IVALICE_DEV_NATIVE_MI","IVALICE_DEV_NATIVE_SPI","IVALICE_DEV_NATIVE_GXWAIT","IVALICE_DEV_NATIVE_RAMPOLL",
    "IVALICE_DEV_NATIVE_WAIT_JUMP","IVALICE_DEV_NATIVE_HALT7_SKIP","IVALICE_DEV_NATIVE_ADPCM","IVALICE_DEV_NATIVE_SCAN",
    "IVALICE_DEV_NATIVE_INDEX","IVALICE_DEV_ROM_RAM","IVALICE_DEV_BLOCKS","IVALICE_DEV_BLOCK_ROW_MAP","IVALICE_DEV_BLOCKS_CHAIN",
    "IVALICE_DEV_BUS_FAST","IVALICE_DEV_3D_WAIT","IVALICE_DEV_3D_START","IVALICE_DEV_3D_ROWS","IVALICE_DEV_3D_BANDS",
    "IVALICE_DEV_2D_WORKERS","IVALICE_DEV_2D_LATE","IVALICE_DEV_WIDE","IVALICE_DEV_RTC_SEED","IVALICE_DEV_MODS_DIR"};
static void snap_switches(char* out,size_t capacity){
    size_t used=0;out[0]=0;
    for(size_t i=0;i<sizeof(snap_switch_names)/sizeof(snap_switch_names[0]);++i){
        const char* v=getenv(snap_switch_names[i]);if(!v || !*v)continue;
        int n=snprintf(out+used,capacity-used,"%s%s=%s",used?" ":"",snap_switch_names[i]+12,v);
        if(n<0 || (size_t)n>=capacity-used){out[used]=0;break;}used+=(size_t)n;
    }
}

/* The runtime's own state (this file's translation unit and the translator ABI globals). */
static void snapshot_core(DevSnap* s){
    const DevBootProfile* p=profile;
    {   /* Build identity: a snapshot loads only into the build (banks, memory map) that wrote it. */
        typedef struct {char name[64];unsigned banks[2],blocks[2],ram_count,image_count;uint32_t ram_base[16],ram_size[16];} SnapBuild;
        SnapBuild id;
        memset(&id,0,sizeof(id));snprintf(id.name,sizeof(id.name),"%s",p->name);
        for(unsigned c=0;c<2;++c){id.banks[c]=p->banks[c].count;id.blocks[c]=p->blocks[c].count;}
        id.ram_count=(unsigned)p->ram_count;id.image_count=(unsigned)p->image_count;
        for(size_t i=0;i<p->ram_count;++i){id.ram_base[i]=p->ram[i].base;id.ram_size[i]=p->ram[i].size;}
        if(s->saving)dev_snap_blob(s,"build",&id,sizeof(id));
        else{SnapBuild stored;dev_snap_blob(s,"build",&stored,sizeof(stored));
            require(!memcmp(&stored,&id,sizeof(id)),"snapshot: written by a different build (banks or memory map differ)");}
    }
    {   char now[1024];snap_switches(now,sizeof(now));const void* loaded=NULL;
        const size_t n=dev_snap_vblob(s,"switches",now,strlen(now),&loaded);
        if(!s->saving && (n!=strlen(now) || memcmp(loaded,now,n)))
            fprintf(stderr,"DEV_SNAPSHOT_SWITCHES_DIFFER saved=\"%.*s\" now=\"%s\"\n",(int)n,(const char*)loaded,now);
    }
    /* CPUs and the scheduler clock. */
    DEV_SNAP(s,contexts);DEV_SNAP(s,g_cpu);DEV_SNAP(s,active);DEV_SNAP(s,g_nds_active);DEV_SNAP(s,done);DEV_SNAP(s,cycles);
    DEV_SNAP(s,steps);DEV_SNAP(s,thumb_steps);DEV_SNAP(s,mmio_writes);DEV_SNAP(s,calls);
    DEV_SNAP(s,g_insn_count);DEV_SNAP(s,g_last_data_addr);DEV_SNAP(s,g_last_code_pc);DEV_SNAP(s,g_runtime_cycles);
    DEV_SNAP(s,g_insn_hook_armed);DEV_SNAP(s,g_nds_fast_limit);DEV_SNAP(s,g_nds_unwinding);DEV_SNAP(s,g_runtime_break_pc);
    /* Memory timing model (NDS_PROFILE_MEM_TIMING) and its page classes. */
    DEV_SNAP(s,g_memt_itcm_limit);DEV_SNAP(s,g_memt_dtcm_base);DEV_SNAP(s,g_memt_dtcm_size);
    DEV_SNAP(s,g_cp15_dcache_page);DEV_SNAP(s,g_cp15_icache_page);DEV_SNAP(s,g_cp15_class_ready);DEV_SNAP(s,g_cp15_timing_generation);
    DEV_SNAP(s,g_arm9_code_pub_gen);DEV_SNAP(s,g_arm9_code_class_shift);DEV_SNAP(s,g_arm9_itcm_code_limit);
    DEV_SNAP(s,g_busf_itcm_limit);DEV_SNAP(s,g_busf_dtcm_base);DEV_SNAP(s,g_busf_dtcm_limit);
    /* Guest memory: every RAM backing of the profile, then CP15 (with ITCM/DTCM). */
    for(size_t i=0;i<p->ram_count;++i){char name[16];snprintf(name,sizeof(name),"ram.%u",(unsigned)i);dev_snap_blob(s,name,memory[i],p->ram[i].size);}
    DEV_SNAP(s,cp15);DEV_SNAP(s,wram_control);DEV_SNAP(s,ipc);DEV_SNAP(s,exmem);
    /* Devices. The card's source and save-chip bindings are this run's own; keep them. */
    {   const DevCardSource source=card.source;const DevCardSerial serial=card.serial;const unsigned immediate=card.serial_immediate;
        DEV_SNAP(s,card);card.source=source;card.serial=serial;card.serial_immediate=immediate;}
    DEV_SNAP(s,card_seen);DEV_SNAP(s,card_hold_until);DEV_SNAP(s,wifi_seen);
    DEV_SNAP(s,dma);DEV_SNAP(s,timers);DEV_SNAP(s,timer_now);DEV_SNAP(s,timer_deadline);
    {const unsigned immediate=maths.immediate;DEV_SNAP(s,spi);DEV_SNAP(s,maths);maths.immediate=immediate;}
    DEV_SNAP(s,raster);DEV_SNAP(s,input);DEV_SNAP(s,rtc);DEV_SNAP(s,wifi);
    DEV_SNAP(s,wifi_wait);DEV_SNAP(s,post_flag);DEV_SNAP(s,irq_depth);DEV_SNAP(s,irq_operations);DEV_SNAP(s,irq_entries);DEV_SNAP(s,irq_returns);
    DEV_SNAP(s,halted);DEV_SNAP(s,idle_operations);DEV_SNAP(s,geometry_stall_ticks);
    DEV_SNAP(s,halt_entries);DEV_SNAP(s,halt_wakes);DEV_SNAP(s,halt_ticks);
    DEV_SNAP(s,ivalice_bus_fast_v1.dma);DEV_SNAP(s,ivalice_bus_fast_v1.last_width);DEV_SNAP(s,ivalice_bus_fast_v1.last_write);
    DEV_SNAP(s,ivalice_bus_fast_v1.last_address);DEV_SNAP(s,ivalice_bus_fast_v1.last_value);DEV_SNAP(s,ivalice_bus_fast_v1.reads);
    DEV_SNAP(s,slice_live);DEV_SNAP(s,slice_writes);DEV_SNAP(s,ivalice_bus_store_v1.writes);
    /* Input: the replay file is read again at resume; only its position and the held state are stored. */
    {   unsigned count=input_replay.count;DEV_SNAP(s,count);
        require(count==input_replay.count,"snapshot: resume needs the same input replay file");
        DEV_SNAP(s,input_replay.next);DEV_SNAP(s,input_replay.buttons);DEV_SNAP(s,input_replay.touch);}
    DEV_SNAP(s,step_buttons);DEV_SNAP(s,step_touch);DEV_SNAP(s,live_buttons);DEV_SNAP(s,live_touch);
    DEV_SNAP(s,window_changes);DEV_SNAP(s,window_pressed_reads);DEV_SNAP(s,native_watchdog_samples);
    /* Native slice scheduler and region-code boundary state (exact speed modes). */
    DEV_SNAP(s,trace);snapshot_region_lean(s);DEV_SNAP(s,ivalice_tight_step_end);
    DEV_SNAP(s,slice_skip_advance);DEV_SNAP(s,slice_budget);DEV_SNAP(s,slice_video_edge);DEV_SNAP(s,slice_frame);
    DEV_SNAP(s,slice_count);DEV_SNAP(s,slice_turns);DEV_SNAP(s,slice_skipped);DEV_SNAP(s,slice_ends);
    DEV_SNAP(s,slice_ctx_defer);DEV_SNAP(s,turn_mode_ok);DEV_SNAP(s,slice_pending_yield);DEV_SNAP(s,slice_yielded);
    DEV_SNAP(s,slice_halt_hops);DEV_SNAP(s,slice_halt_hop_ticks);DEV_SNAP(s,slice_halt_bound);DEV_SNAP(s,slice_halt_busy);
    DEV_SNAP(s,slice_halt_other_halted);DEV_SNAP(s,slice_spin);
    DEV_SNAP(s,halt7_why);DEV_SNAP(s,halt7_catchups);DEV_SNAP(s,halt7_catch_ticks);DEV_SNAP(s,card_long_steps);DEV_SNAP(s,card_long_ticks);
    /* Native routine state that can span turns, plus the counters the end-of-run reports print. */
    DEV_SNAP(s,np);DEV_SNAP(s,np_extra);DEV_SNAP(s,np_in_slice);DEV_SNAP(s,npc);
    DEV_SNAP(s,ntp);DEV_SNAP(s,ns_shadow);DEV_SNAP(s,sc_shadow);
    DEV_SNAP(s,wide_terrain_sp);DEV_SNAP(s,wide_terrain_written);
    DEV_SNAP(s,wide_terrain_calls);DEV_SNAP(s,wide_terrain_other);DEV_SNAP(s,wide_terrain_refused);DEV_SNAP(s,wide_terrain_repeat);
    DEV_SNAP_NAMED(s, "nm_calls", memory_calls);
    DEV_SNAP_NAMED(s, "nm_done", memory_completed);
    DEV_SNAP_NAMED(s, "nm_bytes", memory_bytes_written);
    DEV_SNAP_NAMED(s, "nm_cycles", memory_cycles);
    DEV_SNAP_NAMED(s, "nm_guest", memory_guest_instructions);
    DEV_SNAP_NAMED(s, "nm_fallbacks", memory_fallbacks);
    DEV_SNAP_NAMED(s, "nm_match", memory_matches);
    DEV_SNAP_NAMED(s, "nm_mismatch", memory_mismatches);
    DEV_SNAP_NAMED(s, "nm_interrupted", memory_interruptions);
    DEV_SNAP_NAMED(s, "nm_abandoned", memory_checks_abandoned);
    DEV_SNAP_NAMED(s, "nm_refused", memory_refused_regions);
    DEV_SNAP_NAMED(s, "nm_refused_listed", memory_refusals_logged);
    DEV_SNAP(s,block_cpu);DEV_SNAP(s,block_stopped);DEV_SNAP(s,block_frame);DEV_SNAP(s,block_calls);DEV_SNAP(s,block_continued);
    DEV_SNAP(s,block_stops);DEV_SNAP(s,block_direct);
    DEV_SNAP_NAMED(s, "nc_hits", card_loop_entries);
    DEV_SNAP_NAMED(s, "nc_pages", card_transfer_steps);
    DEV_SNAP_NAMED(s, "nc_words", card_words_read);
    DEV_SNAP_NAMED(s, "nc_ticks", card_transfer_ticks);
    DEV_SNAP_NAMED(s, "nc_fallbacks", card_fallbacks);
    DEV_SNAP_NAMED(s, "nc_match", card_matches);
    DEV_SNAP_NAMED(s, "nc_mismatch", card_mismatches);
    DEV_SNAP_NAMED(s, "nc_abandoned", card_checks_abandoned);
    DEV_SNAP_NAMED(s, "nc_instructions", card_instructions);
    DEV_SNAP_NAMED(s, "nc_stop_short", card_short_steps);
    DEV_SNAP_NAMED(s, "nc_stop", card_stop_reasons);
    DEV_SNAP_NAMED(s, "nc_bound", card_device_limits);
    DEV_SNAP_NAMED(s, "nc_clock_match", card_clock_matches);
    DEV_SNAP_NAMED(s, "nc_clock_mismatch", card_clock_mismatches);
    DEV_SNAP_NAMED(s, "nc_clock_irq", card_clock_interruptions);
    DEV_SNAP(s,card_pages);DEV_SNAP(s,card_page_digest);
    DEV_SNAP(s,na_calls);DEV_SNAP(s,na_done);DEV_SNAP(s,na_samples);DEV_SNAP(s,na_cycles);DEV_SNAP(s,na_guest);DEV_SNAP(s,na_fallbacks);
    DEV_SNAP(s,na_match);DEV_SNAP(s,na_mismatch);DEV_SNAP(s,na_interrupted);DEV_SNAP(s,na_abandoned);
    DEV_SNAP(s,na_exact_entries);DEV_SNAP(s,na_exact_instructions);DEV_SNAP(s,na_exact_stops);DEV_SNAP(s,na_exact_refused);
    DEV_SNAP(s,sc_calls);DEV_SNAP(s,sc_done);DEV_SNAP(s,sc_found);DEV_SNAP(s,sc_entries);
    DEV_SNAP(s,sc_exact_entries);DEV_SNAP(s,sc_exact_instructions);DEV_SNAP(s,sc_exact_stops);
    DEV_SNAP(s,ns_calls);DEV_SNAP(s,ns_native);DEV_SNAP(s,ns_found);DEV_SNAP(s,ns_entries);DEV_SNAP(s,ns_instructions);DEV_SNAP(s,ns_fallbacks);
    DEV_SNAP(s,ns_predicted);DEV_SNAP(s,ns_match);DEV_SNAP(s,ns_mismatch);DEV_SNAP(s,ns_nested);DEV_SNAP(s,ns_abandoned);DEV_SNAP(s,ns_irq_during);
    DEV_SNAP(s,ntp_calls);DEV_SNAP(s,ntp_code_fallbacks);DEV_SNAP(s,ntp_decisions);DEV_SNAP(s,ntp_halts);DEV_SNAP(s,ntp_waits);
    DEV_SNAP(s,ntp_exit_ok);DEV_SNAP(s,ntp_exit_bad);DEV_SNAP(s,ntp_irqs);DEV_SNAP(s,ntp_irq_max);DEV_SNAP(s,ntp_halt_waits_without_irq);
    DEV_SNAP(s,ntp_wait_steps);DEV_SNAP(s,ntp_wait_ticks);DEV_SNAP(s,ntp_abandoned);
}
/* Every module, in a fixed order. */
static void snapshot_walk(DevSnap* s){
    snapshot_core(s);
    dev_video_snapshot(s);
    dev_video_backend_snapshot(s);
    dev_geometry_snapshot(s);
    dev_audio_snapshot(s);
    const unsigned char owns=(unsigned char)(dev_save_owns(profile->card_backup)!=0);unsigned char has_save=owns;DEV_SNAP(s,has_save);
    require(has_save==owns,"snapshot: save chip presence differs");
    if(has_save)dev_save_snapshot((DevSave*)profile->card_backup.context,s);
    char end[4]="end";dev_snap_blob(s,"end",end,sizeof(end));
}

static uint64_t snap_frames[64];static unsigned snap_frame_count,snap_frame_next,snap_stop;
static const char* snap_out;
static void snapshot_setup(void){
    snap_frame_count=snap_frame_next=0;snap_out=NULL;snap_stop=0;
    const char* at=getenv("IVALICE_DEV_SNAPSHOT_AT");const char* out=getenv("IVALICE_DEV_SNAPSHOT_OUT");
    const char* stop=getenv("IVALICE_DEV_SNAPSHOT_STOP");
    if(!at || !*at){require(!out || !*out,"IVALICE_DEV_SNAPSHOT_OUT needs IVALICE_DEV_SNAPSHOT_AT");return;}
    require(out && *out,"IVALICE_DEV_SNAPSHOT_AT needs IVALICE_DEV_SNAPSHOT_OUT");
    for(const char* c=at;*c;){
        char* end;errno=0;const unsigned long long f=strtoull(c,&end,10);
        require(*c>='0' && *c<='9' && end!=c && errno!=ERANGE && f && snap_frame_count<64,"IVALICE_DEV_SNAPSHOT_AT must be frames F[,F...] (1..64 of them)");
        require(!snap_frame_count || f>snap_frames[snap_frame_count-1],"IVALICE_DEV_SNAPSHOT_AT frames must increase");
        snap_frames[snap_frame_count++]=f;c=end;if(*c==','){++c;require(*c!=0,"IVALICE_DEV_SNAPSHOT_AT must be frames F[,F...]");}else require(!*c,"IVALICE_DEV_SNAPSHOT_AT must be frames F[,F...]");
    }
    require(snap_frame_count==1 || strstr(out,"{frame}"),"IVALICE_DEV_SNAPSHOT_OUT needs {frame} for several frames");
    snap_out=out;snap_stop=stop && !strcmp(stop,"1");
    require(!stop || !*stop || !strcmp(stop,"0") || snap_stop,"IVALICE_DEV_SNAPSHOT_STOP must be 0 or 1");
    require(!step_control,"snapshots cannot be combined with interactive steps");
    fprintf(stderr,"DEV_SNAPSHOT_PLAN frames=%s stop=%u\n",at,snap_stop);
}
static void snapshot_path(char* path,size_t capacity,uint64_t frame){
    const char* mark=strstr(snap_out,"{frame}");
    int n=mark?snprintf(path,capacity,"%.*s%llu%s",(int)(mark-snap_out),snap_out,(unsigned long long)frame,mark+7):snprintf(path,capacity,"%s",snap_out);
    require(n>0 && (size_t)n<capacity,"snapshot path too long");
}
/* The whole machine as a file image in memory (header, sections, checksum). */
static void snapshot_image(DevSnapFile* f){
    memset(f,0,sizeof(*f));f->base.saving=1;f->base.blob=snap_blob;f->base.vblob=snap_vblob;f->base.fail=snap_fail;
    f->layout=1469598103934665603ull;
    {const char magic[8]={'I','V','S','N','A','P','0','1'};const uint32_t head[2]={DEV_SNAP_VERSION,dev_video_snapshot_display()};const uint64_t layout=0;
     snap_put(f,magic,8);snap_put(f,head,8);snap_put(f,&layout,8);}
    snapshot_walk(&f->base);
    memcpy(f->data+16,&f->layout,8);
    {const uint64_t h=snap_hash(f->data,f->size);snap_put(f,&h,8);}
}
/* Writes `f` to `path` through a temporary file. */
static int snapshot_write(const DevSnapFile* f,const char* path,int replace){
    char temporary[4200];
    if(snprintf(temporary,sizeof(temporary),"%s.partial",path)>=(int)sizeof(temporary))return 0;
    FILE* file=fopen(temporary,"wb");if(!file)return 0;
    const int ok=fwrite(f->data,1,f->size,file)==f->size && !fflush(file);fclose(file);
    if (ok && (replace ? dev_replace_file(temporary, path) : rename(temporary, path) == 0)) {
        return 1;
    }
    remove(temporary);
    return 0;
}
static void snapshot_take(void){
    const uint64_t frame=dev_video_frames();
    if(frame!=snap_frames[snap_frame_next]){
        fprintf(stderr,"DEV_SNAPSHOT_MISSED requested=%llu observed=%llu\n",(unsigned long long)snap_frames[snap_frame_next],(unsigned long long)frame);
        dev_fail("snapshot frame was passed (resumed after it?)");
    }
    require(!block_active && !rb_running,"snapshot: a region block is running");
    require(!nm_shadow.pending && !na_shadow.pending && !nc_shadow.pending,"snapshot: a shadow-mode check is pending (shadow modes are not supported)");
    const double t0=dev_elapsed_seconds();
    DevSnapFile f;snapshot_image(&f);
    char path[4096];snapshot_path(path,sizeof(path),frame);
    FILE* probe=fopen(path,"rb");if(probe){fclose(probe);dev_fail("snapshot output already exists");}
    require(snapshot_write(&f,path,0),"snapshot output write failed");
    fprintf(stderr,"DEV_SNAPSHOT_SAVED frame=%llu instructions=%llu bytes=%llu seconds=%.3f path=%s\n",(unsigned long long)frame,steps,
            (unsigned long long)f.size,dev_elapsed_seconds()-t0,path);
    free(f.data);
    ++snap_frame_next;
    if(snap_frame_next==snap_frame_count && snap_stop)dev_fail("snapshot taken");
}
/* Reads a snapshot file and checks it against this build without changing anything.
 * Returns NULL (f holds the image, ready to apply) or why it cannot be loaded. */
static const char* snapshot_open(DevSnapFile* f,const char* path){
    memset(f,0,sizeof(*f));f->base.saving=0;f->base.blob=snap_blob;f->base.vblob=snap_vblob;f->base.fail=snap_fail;
    FILE* file=fopen(path,"rb");if(!file)return dev_state_open_reason(errno);
    for(;;){
        snap_need(f,1<<20);const size_t n=fread(f->data+f->size,1,f->capacity-f->size,file);f->size+=n;if(!n)break;
        /* Some other file of many gigabytes must not fill the memory: that would end the game. */
        if(f->size<8 || memcmp(f->data,"IVSNAP01",8))break;
    }
    const int bad=ferror(file);fclose(file);
    if(bad)return "the state file could not be read";
    if(f->size<32 || memcmp(f->data,"IVSNAP01",8))return "not a Project Ivalice state file";
    {uint32_t head[2];memcpy(head,f->data+8,8);if(head[0]!=DEV_SNAP_VERSION)return "the state file is from another version of Project Ivalice";}
    {uint64_t h;memcpy(&h,f->data+f->size-8,8);if(h!=snap_hash(f->data,f->size-8))return "the state file is damaged";}
    {   /* Same build and layout: compare with this running build's own fingerprint. */
        uint64_t stored;memcpy(&stored,f->data+16,8);
        DevSnapFile live;snapshot_image(&live);const uint64_t now=live.layout;free(live.data);
        if(stored!=now)return "the state was made by a different game build or version (standard/widescreen)";
    }
    f->size-=8;f->at=24;return NULL;
}
/* Replaces the running machine with the opened image `f` (snapshot_open succeeded). */
static void snapshot_apply(DevSnapFile* f,int keep_save){
    f->base.keep_save=keep_save;
    snapshot_walk(&f->base);
    require(f->at==f->size,"snapshot: trailing data (different build?)");
    {uint32_t display;memcpy(&display,f->data+12,4);dev_video_snapshot_loaded(display);}
    /* Speed caches are not in the file: invalidate them as a CP15/WRAMCNT mapping change does,
     * so region code, write generations and the RAM page table refill from the restored memory. */
    ++rb_map_epoch;++rb_watch_epoch;bus_fast_flush();++gen_epoch;
    while(snap_frame_next<snap_frame_count && snap_frames[snap_frame_next]<=dev_video_frames())++snap_frame_next; /* already behind us */
    if (host_window) {
        dev_window_snapshot_loaded(host_window);
        /* A run can begin in the middle of a summon: its first picture is drawn before the window has shown anything. */
        dev_geometry_set_scene_view(dev_window_shows_scenes(host_window));
        /* A page can need its first picture without the game's own windows. The window has not seen the page yet, so
         * the state says what was asked for. */
        int page = dev_window_presented_ui(host_window);
        const int saved_page = dev_video_restored_request();
        if (saved_page && dev_window_shows_scenes(host_window)) {
            page = saved_page;
        }
        dev_geometry_set_presented_ui(dev_geometry_width() > 256u ? page : 0);
    }
}
/* Before the first turn: replace the freshly booted state with the snapshot's.
 * Returns 1 when the run now continues from a snapshot. */
static int snapshot_resume(void){
    const char* path=getenv("IVALICE_DEV_RESUME_FROM");if(!path || !*path)return 0;
    require(!step_control,"resume cannot be combined with interactive steps");
    const double t0=dev_elapsed_seconds();
    DevSnapFile f;const char* why=snapshot_open(&f,path);
    if(why){fprintf(stderr,"DEV_SNAPSHOT_REFUSED reason=\"%s\" path=%s\n",why,path);dev_fail("snapshot cannot be resumed here");}
    snapshot_apply(&f,0);
    fprintf(stderr,"DEV_SNAPSHOT_RESTORED frame=%llu instructions=%llu seconds=%.3f path=%s\n",(unsigned long long)dev_video_frames(),steps,
            dev_elapsed_seconds()-t0,path);
    free(f.data);
    return 1;
}

/* ===== Player save states (F5 / F8, State menu; window runs only) =====
 * One slot: IVALICE_DEV_STATE_FILE, else <LOCALAPPDATA>\ProjectIvalice\states\state-1.ivsnap
 * (Linux: $XDG_DATA_HOME or ~/.local/share, /ProjectIvalice/states/state-1.ivsnap).
 * The same whole-machine snapshot, with two differences: loading keeps the in-game
 * save chip and the session save file as they are (so a load never changes the
 * player's save, current.bin or its backups), and keeps the keys held right now. */
#ifdef _WIN32
int _mkdir(const char*); /* the C runtime's; <direct.h> is not included because MinGW's pulls in <io.h>,
                          * which the include path resolves to ndsrecomp's runner/src/io.h */
#define snap_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define snap_mkdir(p) mkdir((p),0755)
#endif
static int player_state_path(char* path,size_t capacity){
    const char* chosen=getenv("IVALICE_DEV_STATE_FILE");
    if(chosen && *chosen){int n=snprintf(path,capacity,"%s",chosen);return n>0 && (size_t)n<capacity;}
#ifdef _WIN32
    const char* base=getenv("LOCALAPPDATA");const char* tail="";
#else
    const char* base=getenv("XDG_DATA_HOME");const char* tail="";
    if(!base || !*base){base=getenv("HOME");tail="/.local/share";}
#endif
    if(!base || !*base)return 0;
    char folder[4096];
    const char sep=
#ifdef _WIN32
        '\\';
#else
        '/';
#endif
    int n=snprintf(folder,sizeof(folder),"%s%s%cProjectIvalice",base,tail,sep);if(n<=0 || (size_t)n>=sizeof(folder))return 0;
    snap_mkdir(folder);
    n=snprintf(folder+n,sizeof(folder)-(size_t)n,"%cstates",sep);if(n<=0)return 0;
    snap_mkdir(folder);
    n=snprintf(path,capacity,"%s%cstate-1.ivsnap",folder,sep);return n>0 && (size_t)n<capacity;
}
/* Once per picture. The game believes that it has saved, so the player must hear that the disk refused it. */
static void tell_of_unwritten_save(void) {
    if (!dev_save_owns(profile->card_backup)) {
        return;
    }
    if (dev_save_take_failure((DevSave*)profile->card_backup.context)) {
        fputs("DEV_SAVE_NOT_WRITTEN\n", stderr);
        dev_window_notice(host_window, "Your save could not be written to the disk. Check the drive, then save again.");
    }
}
/* Called between two turns with a viewer request (1 save, 2 load). Never stops the game. */
static void player_state(unsigned request){
    char path[4096],message[256];const double t0=dev_elapsed_seconds();
    if(!player_state_path(path,sizeof(path))){dev_window_notice(host_window,"Save states are unavailable (no user data folder)");return;}
    if(request==1){
        if(block_active || rb_running || nm_shadow.pending || na_shadow.pending || nc_shadow.pending){
            dev_window_notice(host_window,"Could not save the state here; try again in a moment");return;}
        DevSnapFile f;snapshot_image(&f);
        const int ok=snapshot_write(&f,path,1);
        fprintf(stderr,"DEV_STATE_SAVED ok=%d frame=%llu instructions=%llu bytes=%llu seconds=%.3f path=%s\n",ok,
                (unsigned long long)dev_video_frames(),steps,(unsigned long long)f.size,dev_elapsed_seconds()-t0,path);
        free(f.data);
        dev_window_notice(host_window,ok?"State saved":"Could not save the state (file not writable)");
        return;
    }
    dev_bring_back_old_file(path);
    DevSnapFile f;const char* why=snapshot_open(&f,path);
    if(why){
        free(f.data);
        dev_state_refusal(message,sizeof(message),why);
        fprintf(stderr,"DEV_STATE_REFUSED reason=\"%s\" path=%s\n",why,path);
        dev_window_notice(host_window,message);return;
    }
    /* What the player is holding right now stays held; the state's own held keys do not come back. */
    const uint32_t held=live_buttons;const DevTouch touch=live_touch;
    const unsigned long long changes=window_changes,reads=window_pressed_reads;
    snapshot_apply(&f,1);
    live_buttons=held;live_touch=touch;window_changes=changes;window_pressed_reads=reads;
    apply_development_input();
    fprintf(stderr,"DEV_STATE_LOADED frame=%llu instructions=%llu seconds=%.3f path=%s\n",(unsigned long long)dev_video_frames(),steps,
            dev_elapsed_seconds()-t0,path);
    free(f.data);
    dev_window_notice(host_window,"State loaded");
}
/* IVALICE_DEV_STATE_SCRIPT=save@F,load@F,... (developer tool; headless or window): runs the
 * player's save/load (above, same file) at the first turn boundary after frame F completes,
 * one step after another. After a load the frame count goes back, so "load@F" may repeat:
 * save@6300,load@6400,load@6400 plays 6300..6400 three times. Used to test F5/F8 headless
 * and to restore one state many times cheaply. */
static uint64_t state_script_frame[64];static unsigned char state_script_op[64];
static unsigned state_script_count,state_script_next;
static void state_script_setup(void){
    state_script_count=state_script_next=0;
    const char* text=getenv("IVALICE_DEV_STATE_SCRIPT");if(!text || !*text)return;
    for(const char* c=text;*c;){
        unsigned op=!strncmp(c,"save@",5)?1u:!strncmp(c,"load@",5)?2u:0u;
        require(op && state_script_count<64,"IVALICE_DEV_STATE_SCRIPT must be save@F / load@F steps, comma separated (at most 64)");
        c+=5;char* end;errno=0;const unsigned long long f=strtoull(c,&end,10);
        require(*c>='0' && *c<='9' && end!=c && errno!=ERANGE,"IVALICE_DEV_STATE_SCRIPT frame must be a number");
        state_script_frame[state_script_count]=f;state_script_op[state_script_count++]=(unsigned char)op;
        c=end;if(*c==',')++c;else require(!*c,"IVALICE_DEV_STATE_SCRIPT steps are separated by commas");
    }
    fprintf(stderr,"DEV_STATE_SCRIPT steps=%u\n",state_script_count);
}
/* Main loop, between turns: one due step (its frame reached) per call. Returns 1 if one ran. */
static int state_script_step(void){
    if(state_script_next>=state_script_count || dev_video_frames()<state_script_frame[state_script_next])return 0;
    player_state(state_script_op[state_script_next++]);
    return 1;
}
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
