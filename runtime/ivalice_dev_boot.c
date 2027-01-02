/* Development runner. Guest semantics run ONLY in generated native C.
 * Explicit BIOS-free post-loader profiles; no guest CPU interpreter. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* lstat in dev_replace_file.h, before the first system header */
#endif
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "runtime_arm.h"
#include "dev_native_bank.h"
#include "ivalice_ipc.h"
#include "ivalice_exmem.h"
#include "dev_video.h"
#include "dev_boot.h"
#include "dev_cp15.h"
#include "dev_cpu.h"
#include "dev_wram.h"
#include "dev_dma.h"
#include "dev_card.h"
#include "dev_geometry.h"
#include "dev_timer.h"
#include "dev_spi.h"
#include "dev_math.h"
#include "dev_native_mi.h"
#include "dev_native_poll.h"
#include "dev_native_adpcm.h"
#include "dev_native_scan.h"
#include "dev_sound.h"
#include "dev_bios_sound.h"
#include "dev_audio.h"
#include "dev_raster.h"
#include "dev_input.h"
#include "dev_input_replay.h"
#include "dev_step.h"
#include "dev_window.h"
#include "dev_perf.h"
#include "dev_rtc.h"
#include "dev_flash.h"
#include "dev_wifi.h"
#include "dev_native_card.h"
#include "dev_native_slice.h"
#include "dev_spin_wait.h"
#include "dev_block_watch.h"
#include "dev_region_chain.h"
#include "dev_region_lean.h"
#include "dev_frame_profile.h"
#include "dev_time_sample.h"
#include "dev_mods.h"
#include "dev_portrait_repair.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include "abi_globals.inc"
NdsCpu g_nds_active;
static ArmCpuState contexts[2];
static DevCp15 cp15;
static DevDma dma;
static void request_hblank_dma(void){dev_dma_hblank(&dma);}
static void request_vblank_dma(void){dev_dma_vblank(&dma);}
static DevCard card;
static DevTimer timers;
/* Exact lazy timer clock. Without a counter overflow, dev_timer_advance is
 * additive (prescaler phase and counters compose) and raises no IRQ, so the
 * per-turn call may be deferred until the first turn whose clock reaches the
 * earliest possible overflow. Register accesses first catch up to the clock of
 * that CPU's latest turn, i.e. the exact state the eager per-turn call left. */
static uint64_t timer_now[2],timer_deadline[2];
/* Exact lazy card/WiFi clocks. While idle, the per-turn advances only store the
 * running maximum of the shared tick (card: no ROM/serial transfer and no EEPROM
 * program cycle that a chip-select release may have started; WiFi: powered off
 * with no pending IRQ). Track that maximum and store it on the first access,
 * power change or turn that leaves idle, which is the state the eager calls kept. */
static uint64_t card_seen,card_hold_until,wifi_seen;
static DevSpi spi;
static DevMath maths;
static DevRaster raster;
static DevInput input;
static DevRtc rtc;
static DevWifi wifi;
/* dma_bus and last_bus_* live in the published struct of the tight2 inline RAM path
 * (runtime/dev_region_lean.h), which reads and writes them exactly as dev_bus_fast.inc does. */
IvaliceBusFast ivalice_bus_fast_v1;
#define dma_bus (ivalice_bus_fast_v1.dma)
/* The native slice's store count and flag live in the published struct of the tight4 inline
 * store (dev_region_lean.h), which updates them exactly as the runtime's store path does. */
IvaliceBusStore ivalice_bus_store_v1;
#define slice_live (ivalice_bus_store_v1.slice_live)
#define slice_writes (ivalice_bus_store_v1.slice_writes)
static unsigned wram_control,wifi_wait;
static unsigned post_flag[2];
static unsigned irq_depth[2];
static unsigned long long irq_operations;
static unsigned long long irq_entries[2],irq_returns[2];
static unsigned halted[2];
static unsigned long long idle_operations;
static unsigned long long geometry_stall_ticks;
static unsigned long long halt_entries[2],halt_wakes[2],halt_ticks[2];
/* Host-native return gate; no guest BIOS code or executable bytes live here. */
#define DEV_IRQ_RETURN 0xfffffe00u
static const DevBootProfile* profile;
static uint8_t* memory[16];
static unsigned long long cycles[2];
static IvaliceIpcState ipc;
static IvaliceExmemState exmem;
static unsigned active,done[2];
static unsigned long long steps,limit=5000,thumb_steps,mmio_writes,calls;
/* Player session (IVALICE_DEV_PLAYER_SESSION=1 from run_dev_boot.py --player-session, window
 * only): no wall-time, instruction, IRQ-wrapper, halt-idle or IPC event limit, so the game runs
 * until the player quits. The IPC counter is 32-bit: in a player session it is moved into a
 * 64-bit total before it gets large. Tests, replays and every other run keep their limits. */
static unsigned player_session;
static unsigned long long ipc_events_retired;
static inline void ipc_session_room(void){
    if(player_session){
        if(ipc.events>=0x80000000u){ipc_events_retired+=ipc.events;ipc.events=0;}
        ipc.event_limit=UINT32_MAX; /* also after an F8 state load */
    }
}
static DevWindow* host_window;
static DevInputReplay input_replay;
static unsigned replay_tail_frames,step_control;
static DevNativeIndex* native_index[2];
static uint32_t step_buttons;
static DevTouch step_touch;
static uint32_t live_buttons;
static DevTouch live_touch;
static unsigned long long window_changes,window_pressed_reads;
static unsigned native_watchdog_samples;
#define last_bus_width (ivalice_bus_fast_v1.last_width)
#define last_bus_write (ivalice_bus_fast_v1.last_write)
#define last_bus_address (ivalice_bus_fast_v1.last_address)
#define last_bus_value (ivalice_bus_fast_v1.last_value)
typedef struct DevTraceInstruction {
    unsigned long long step;unsigned cpu,wram;uint32_t status,regs[16],control,region[2];
} DevTraceInstruction;
typedef struct DevTraceBus {
    unsigned long long step;unsigned cpu,width,writing,device,complete,kind,backing;
    uint32_t pc,address,value,offset;
} DevTraceBus;
static DevTraceInstruction memory_instructions[128];
static DevTraceBus memory_buses[512];
static unsigned long long memory_instruction_count,memory_bus_count;
typedef struct DevTraceWatch {
    unsigned long long step;unsigned cpu,source,complete;uint32_t pc,address,width,before,after;
} DevTraceWatch;
static DevTraceWatch memory_writes[128];
static unsigned memory_watch_ready;
static unsigned long long memory_watch_count;
static uint32_t memory_watch_initial;
static uint8_t* memory_watch_pointer;
static DevTraceInstruction watch_instructions[1088];
static DevTraceBus watch_buses[4608];
static unsigned watch_window_active,watch_instruction_count,watch_bus_count;
static unsigned long long watch_bus_first;
static void dump_memory_trace(void);
static void native_mi_report(void);
static void native_adpcm_report(void);
static void native_scan_report(void);
static IvaliceLeanTrace trace[32]; /* same layout the lean region prologue writes */
static void native_search_tp_report(void);
static void block_report(void);
static void native_card_report(void);
static void slice_report(void);
/* Inlined into every write path (slow-frames: the flat store of bus_write_u*_slow). */
#if defined(_MSC_VER)
#define DEV_FLAT static __forceinline
#elif defined(__GNUC__)
#define DEV_FLAT static inline __attribute__((always_inline))
#else
#define DEV_FLAT static inline
#endif
#define BUS_FAST_FLAT DEV_FLAT
DEV_FLAT void gen_note_write(const uint8_t* first,const uint8_t* last);
static void gen_report(void);
static void bus_fast_report(void); /* dev_bus_fast.inc */
/* Region blocks (dev_region_blocks.inc): opt-in state read by the slow paths. */
static unsigned rb_fast,rb_lean;
/* Lean region code (runtime/dev_region_lean.h): rb_exit and block_turn_steps live in
 * the published struct so that the inline boundary reads them directly. */
IvaliceRegionLean ivalice_region_lean_v1;
#define rb_exit (ivalice_region_lean_v1.exit)
#define block_turn_steps (ivalice_region_lean_v1.turn_steps)
/* Tight region code (--tight shards, dev_region_lean.h): the counters through constant
 * pointers, and the prologue's fast-path step bound (tight_publish). */
unsigned long long* const ivalice_tight_steps=&steps;
unsigned long long* const ivalice_tight_thumb_steps=&thumb_steps;
unsigned long long* const ivalice_tight_cycles=cycles;
IvaliceLeanTrace* const ivalice_tight_trace=trace;
unsigned long long ivalice_tight_step_end;
static uint32_t rb_map_epoch; /* CP15 TCM / WRAMCNT mapping changes */
static void rb_note_write(const uint8_t* first,const uint8_t* last);
static void rb_report(void);
static void misaligned_h_report(void);
static int rb_continue(unsigned cpu);
_Noreturn void dev_fail(const char* reason){
    fprintf(stderr,"DEV_BOOT_STOP reason=%s cpu=%u pc=%08x mode=%s instructions=%llu\n",reason,active,g_cpu.R[15],(g_cpu.cpsr&32)?"Thumb":"ARM",steps);
    block_report();native_card_report();slice_report();gen_report();rb_report();bus_fast_report();
    misaligned_h_report();
    fprintf(stderr,"  CARD transfers=%llu words=%llu rom_words=%llu serial_bytes=%llu\n",(unsigned long long)card.transfers,(unsigned long long)card.words,(unsigned long long)card.rom_words,(unsigned long long)card.serial_bytes);
    native_search_tp_report();
    native_mi_report();native_adpcm_report();native_scan_report();
    if(dma_bus){DevDmaUnit unit;if(dev_dma_next(&dma,active,&unit))fprintf(stderr,"  DMA channel=%u width=%u remaining=%u control=%08x source=%08x destination=%08x\n",unit.channel,unit.width,dma.channel[active][unit.channel].remaining,dma.channel[active][unit.channel].control,unit.source,unit.destination);}
    if(last_bus_width)fprintf(stderr,"  bus address=%08x width=%u write=%u value=%08x\n",last_bus_address,last_bus_width,last_bus_write,last_bus_value);
    if(!strcmp(reason,"BIOS memory unavailable")){
        for(unsigned r=0;r<16;++r)fprintf(stderr,"  BIOS interface r%u=%08x\n",r,g_cpu.R[r]);
        fprintf(stderr,"  BIOS interface exmem=%04x,%04x cpsr=%08x\n",exmem.shared|exmem.local_timing[0],exmem.shared|exmem.local_timing[1],g_cpu.cpsr);
    }
    if(profile)fprintf(stderr,"  runtime IPC events=%u sync=%08x,%08x cpu_steps=%llu,%llu\n",ipc.events,ipc.sync[0],ipc.sync[1],
                       (unsigned long long)g_insn_count[0],(unsigned long long)g_insn_count[1]);
    if(profile && player_session)fprintf(stderr,"  PLAYER_SESSION ipc_events_total=%llu\n",ipc_events_retired+ipc.events);
    if(profile)fprintf(stderr,"  IRQ entries=%llu,%llu returns=%llu,%llu depth=%u,%u\n",irq_entries[0],irq_entries[1],irq_returns[0],irq_returns[1],irq_depth[0],irq_depth[1]);
    if(profile)fprintf(stderr,"  CLOCK cpu=%llu,%llu raster=%llu frames=%llu halted=%u,%u geometry_stall=%llu wall_limit=%.0f elapsed_seconds=%.6f watchdog_samples=%u\n",cycles[0],cycles[1],(unsigned long long)raster.time,(unsigned long long)dev_video_frames(),halted[0],halted[1],geometry_stall_ticks,dev_wall_seconds(),dev_elapsed_seconds(),native_watchdog_samples);
    if(host_window || input_replay.count)fprintf(stderr,"  INPUT host_changes=%llu guest_pressed_reads=%llu replay_applied=%u/%u\n",window_changes,window_pressed_reads,input_replay.next,input_replay.count);
    if(profile && dev_video_frames())fprintf(stderr,"  VIDEO power=%04x display=%08x,%08x\n",dev_video_read(0,0x04000304u,2),dev_video_read(0,0x04000000u,4),dev_video_read(0,0x04001000u,4));
    unsigned count=steps<32?(unsigned)steps:32;
    for(unsigned j=0;j<count;++j){unsigned i=(unsigned)((steps-count+j)%32);fprintf(stderr,"  recent cpu=%u pc=%08x mode=%s\n",trace[i].cpu,trace[i].pc,trace[i].thumb?"Thumb":"ARM");}
    if(profile && profile->memory_trace)dump_memory_trace();
    if(profile)dev_video_capture_checkpoint_if_requested();
    dev_window_destroy(host_window);host_window=NULL;
    dev_video_shutdown();exit(86);
}
/* Inlined (slow frames 2): the hot paths call it several times per scheduler turn. */
DEV_FLAT void require(int ok,const char* why){if(!ok)dev_fail(why);}
static int poll_window_input(void){
    if(!dev_window_poll(host_window,&live_buttons))return 0;
    live_touch=dev_window_touch(host_window);
    return 1;
}
static void apply_development_input(void){
    uint32_t buttons=live_buttons|input_replay.buttons|step_buttons,requests[2];
    spi.touch=step_touch.down?step_touch:(input_replay.touch.down?input_replay.touch:live_touch);
    if(buttons!=input.buttons){++window_changes;fprintf(stderr,"DEV_WINDOW_INPUT frame=%llu buttons=%03x elapsed_seconds=%.6f\n",(unsigned long long)dev_video_frames(),buttons,dev_elapsed_seconds());}
    require(dev_input_set_buttons(&input,buttons,requests),"host button mask invalid");
    ipc.interrupt_flags[0]|=requests[0];ipc.interrupt_flags[1]|=requests[1];
}
static void halt_cpu(void){
    require(profile && profile->cycle_scheduler,"halt requires cycle scheduler");
    if(!halted[active])++halt_entries[active];
    halted[active]=1;ivalice_region_lean_v1.ok=0;
}
static void check_wifi(DevWifiResult result){
    require(result==DEV_WIFI_OK,result==DEV_WIFI_PACKET?"WiFi packet transmission unavailable":
        result==DEV_WIFI_COMMAND?"WiFi serial command unavailable":result==DEV_WIFI_BUSY?"WiFi serial transfer still busy":
        result==DEV_WIFI_CLOCK?"WiFi clock moved backwards":"WiFi register access unsupported");
    ipc.interrupt_flags[1]|=dev_wifi_take_irq(&wifi);
}
/* Earliest clock at which any free-running channel of this CPU overflows.
 * Count-up channels change only when a lower channel overflows. */
static void timer_deadline_update(unsigned cpu){
    static const unsigned shifts[4]={0,6,8,10};
    uint64_t soonest=UINT64_MAX;
    for(unsigned ch=0;ch<4;++ch){const DevTimerChannel* t=&timers.channel[cpu][ch];
        if(!(t->control&0x80u) || (t->control&4u))continue;
        unsigned shift=shifts[t->control&3u];
        uint64_t until=((uint64_t)(0x10000u-t->counter)<<shift)-t->fraction;
        if(until<soonest)soonest=until;
    }
    uint64_t last=timers.last[cpu];
    timer_deadline[cpu]=soonest>UINT64_MAX-last?UINT64_MAX:last+soonest;
}
/* Catch up to the clock of this CPU's latest turn before any register access. */
static void timer_sync(unsigned cpu){
    if(timers.last[cpu]==timer_now[cpu])return;
    uint32_t irq=0;require(dev_timer_advance(&timers,cpu,timer_now[cpu],&irq),"timer clock moved backwards");
    require(irq==0 && timer_now[cpu]<timer_deadline[cpu],"lazy timer deadline missed");
}
static uint8_t* locate_physical(unsigned cpu,uint32_t a,size_t n,unsigned permissions){
    if(!profile || !n)return NULL;
    for(size_t i=0;i<profile->ram_count;++i){
        const DevRamRegion* r=&profile->ram[i];
        if((r->cpu_mask&(1u<<cpu)) && a>=r->base && n<=r->size && (uint64_t)a+n<=(uint64_t)r->base+r->size && (r->permissions&permissions)==permissions)
            return memory[i]+(a-r->base);
    }
    return NULL;
}
static uint8_t* locate(unsigned cpu,uint32_t a,size_t n,unsigned permissions){
    if(!profile || !n)return NULL;
    if(profile->main_ram_mirrors && a>=0x02000000 && a<0x03000000){
        if((uint64_t)a+n>0x03000000ull || (a&0x3fffffu)+n>0x400000u)return NULL;
        a=0x02000000u|(a&0x3fffffu);
    }
    if(profile->ds_wram && a>=0x03000000 && a<0x04000000){
        uint32_t physical=0;if(!dev_wram_address(cpu,wram_control,a,n,&physical))return NULL;a=physical;
    }
    return locate_physical(cpu,a,n,permissions);
}
/* Optional developer RAM tools for disposable private test runs only:
 *   IVALICE_DEV_RAM_DUMP_DIR + IVALICE_DEV_RAM_DUMP_AT=frame[,frame...]
 *     write ARM9 main RAM (0x02000000, 4 MiB) to <dir>/ram-<frame>.bin;
 *   IVALICE_DEV_RAM_POKE=frame:address:width:value[;...]
 *     store a 1/2/4-byte little-endian value into ARM9 RAM at that frame;
 *   IVALICE_DEV_SCREEN_HASH=first:last[:step]
 *     print "DEV_SCREEN_HASH frame=N top=H bottom=H" for completed frames
 *     first..last (every step-th frame). H is a 64-bit FNV-1a over the 24-bit
 *     RGB of each presented pixel. Read-only; used by
 *     tools/compare_native_reference.py to find where two runs' screens
 *     diverge and match again.
 * All act only at completed-frame boundaries between scheduler turns. */
static const char* ram_dump_dir;
static uint64_t ram_dump_at[32];static unsigned ram_dump_count;
static struct {uint64_t frame;uint32_t address,value;unsigned width;} ram_pokes[256];
static unsigned ram_poke_count,ram_tools;
static uint64_t screen_hash_first,screen_hash_last,screen_hash_step;
static uint64_t screen_hash(const uint32_t* pixels,unsigned width){
    uint64_t h=1469598103934665603ull;
    for(unsigned i=0;i<width*192u;++i){h^=pixels[i]&0xffffffu;h*=1099511628211ull;}
    return h;
}
static void read_watch_init(void); /* diagnostic read watch, defined with read_bus */
static void ram_tools_init(void){
    read_watch_init();
    const char* dir=getenv("IVALICE_DEV_RAM_DUMP_DIR");const char* at=getenv("IVALICE_DEV_RAM_DUMP_AT");
    if(dir && *dir && at && *at){
        ram_dump_dir=dir;
        for(const char* s=at;*s && ram_dump_count<32;){char* end;uint64_t f=strtoull(s,&end,10);require(end!=s,"invalid RAM dump frame");
            ram_dump_at[ram_dump_count++]=f;s=*end==','?end+1:end;if(*end && *end!=',')dev_fail("invalid RAM dump frame list");}
    }
    const char* poke=getenv("IVALICE_DEV_RAM_POKE");
    for(const char* s=poke;s && *s && ram_poke_count<256;){
        char* end;uint64_t f=strtoull(s,&end,10);require(*end==':',"invalid RAM poke");s=end+1;
        uint32_t a=(uint32_t)strtoul(s,&end,0);require(*end==':',"invalid RAM poke");s=end+1;
        unsigned w=(unsigned)strtoul(s,&end,10);require(*end==':' && (w==1||w==2||w==4),"invalid RAM poke width");s=end+1;
        uint32_t v=(uint32_t)strtoul(s,&end,0);require(end!=s,"invalid RAM poke value");
        ram_pokes[ram_poke_count].frame=f;ram_pokes[ram_poke_count].address=a;ram_pokes[ram_poke_count].width=w;ram_pokes[ram_poke_count].value=v;++ram_poke_count;
        s=*end==';'?end+1:end;if(*end && *end!=';')dev_fail("invalid RAM poke list");
    }
    const char* hashes=getenv("IVALICE_DEV_SCREEN_HASH");
    if(hashes && *hashes){
        char* end;screen_hash_first=strtoull(hashes,&end,10);require(end!=hashes && *end==':',"invalid screen hash range");
        const char* s=end+1;screen_hash_last=strtoull(s,&end,10);require(end!=s && screen_hash_last>=screen_hash_first,"invalid screen hash range");
        screen_hash_step=1;
        if(*end==':'){s=end+1;screen_hash_step=strtoull(s,&end,10);require(end!=s && screen_hash_step>0,"invalid screen hash step");}
        require(!*end,"invalid screen hash range");
        fprintf(stderr,"DEV_SCREEN_HASH_RANGE first=%llu last=%llu step=%llu\n",(unsigned long long)screen_hash_first,
            (unsigned long long)screen_hash_last,(unsigned long long)screen_hash_step);
    }
    ram_tools=ram_dump_count || ram_poke_count || screen_hash_step;
    if(ram_dump_count || ram_poke_count)fprintf(stderr,"DEV_RAM_TOOLS dumps=%u pokes=%u\n",ram_dump_count,ram_poke_count);
}
static void ram_tools_frame(uint64_t frame){
    for(unsigned i=0;i<ram_poke_count;++i)if(ram_pokes[i].frame==frame){
        uint8_t* p=locate(0,ram_pokes[i].address,ram_pokes[i].width,DEV_W);require(p!=NULL,"RAM poke outside writable ARM9 RAM");
        for(unsigned b=0;b<ram_pokes[i].width;++b)p[b]=(uint8_t)(ram_pokes[i].value>>(8*b));
        gen_note_write(p,p+ram_pokes[i].width-1); /* write generations only */
        fprintf(stderr,"DEV_RAM_POKE frame=%llu address=%08x width=%u value=%08x\n",(unsigned long long)frame,ram_pokes[i].address,ram_pokes[i].width,ram_pokes[i].value);
    }
    for(unsigned i=0;i<ram_dump_count;++i)if(ram_dump_at[i]==frame){
        char path[1024];snprintf(path,sizeof(path),"%s/ram-%llu.bin",ram_dump_dir,(unsigned long long)frame);
        FILE* out=fopen(path,"wb");require(out!=NULL,"RAM dump file unavailable");
        static const uint8_t zero[4096]={0};
        for(uint32_t off=0;off<0x400000u;off+=4096u){const uint8_t* p=locate(0,0x02000000u+off,4096,DEV_R);fwrite(p?p:zero,1,4096,out);}
        fclose(out);fprintf(stderr,"DEV_RAM_DUMP frame=%llu path=%s\n",(unsigned long long)frame,path);
        {const char* v=getenv("IVALICE_DEV_VRAM_DUMP");if(v && v[0]=='1')dev_video_dump_vram(ram_dump_dir,(unsigned long long)frame);}
    }
    if(screen_hash_step && frame>=screen_hash_first && frame<=screen_hash_last && !((frame-screen_hash_first)%screen_hash_step)){
        const uint32_t* top=dev_video_presented_screen(0);const uint32_t* bottom=dev_video_presented_screen(1);
        if(top && bottom){
            fprintf(stderr,"DEV_SCREEN_HASH frame=%llu top=%016llx bottom=%016llx",(unsigned long long)frame,
                (unsigned long long)screen_hash(top,256),(unsigned long long)screen_hash(bottom,256));
            /* In 16:9 also the whole picture: the two screens alone say nothing about its sides. */
            unsigned width=256;const uint32_t* wide=dev_video_presented_wide(1,&width);
            if(wide && width>256)fprintf(stderr," wide=%016llx width=%u",(unsigned long long)screen_hash(wide,width),width);
            fputc('\n',stderr);
        }
    }
}
static uint8_t* view(unsigned cpu,uint32_t a,DevAccess access){
    size_t span=0;uint8_t* tcm=dma_bus?NULL:dev_cp15_resolve(&cp15,cpu,a,access,&span);
    return tcm?tcm:locate(cpu,a,1,access==DEV_FETCH?DEV_R|DEV_X:access==DEV_DATA_WRITE?DEV_W:DEV_R);
}
static int valid_bytes(unsigned cpu,uint32_t a,size_t n,const uint8_t* expected){
    int matches=0;
    if(dev_perf_cpu_active)dev_perf_cpu_phase_begin(DEV_CPU_BYTES);
    if(!n || !expected || (uint64_t)n>0x100000000ull-(uint64_t)a)goto finished;
    uint64_t current=a;size_t offset=0;
    while(offset<n){
        size_t chunk=n-offset,boundary=0x1000u-((uint32_t)current&0xfffu);
        if(chunk>boundary)chunk=boundary;
        size_t span=0;
        const uint8_t* bytes=dma_bus?NULL:dev_cp15_resolve(&cp15,cpu,(uint32_t)current,DEV_FETCH,&span);
        if(bytes){if(chunk>span)chunk=span;}
        else bytes=locate(cpu,(uint32_t)current,chunk,DEV_R|DEV_X);
        // A partial executable allocation can still contain valid bytes.
        // Fall back to the original one-byte lookup, not an early rejection.
        if(!bytes){bytes=view(cpu,(uint32_t)current,DEV_FETCH);chunk=1;}
        if(!bytes)goto finished;
        // Constant instruction-sized comparisons can inline without an external
        // memcmp call. Keep the same exact mapped span and byte semantics,
        // including unaligned host pointers and the one-byte boundary fallback.
        const uint8_t* reference=expected+offset;
        int differs;
        if(chunk==4){
            uint32_t actual,wanted;
            memcpy(&actual,bytes,sizeof(actual));memcpy(&wanted,reference,sizeof(wanted));
            differs=actual!=wanted;
        }else if(chunk==2){
            uint16_t actual,wanted;
            memcpy(&actual,bytes,sizeof(actual));memcpy(&wanted,reference,sizeof(wanted));
            differs=actual!=wanted;
        }else differs=chunk==1?(*bytes!=*reference):memcmp(bytes,reference,chunk);
        if(differs)goto finished;
        offset+=chunk;current+=chunk;
    }
    matches=1;
finished:
    if(dev_perf_cpu_active)dev_perf_cpu_phase_end(DEV_CPU_BYTES);
    return matches;
}
/* Bounded read-only view, consumed synchronously at the renderer hand-off. */
const uint8_t* dev_terrain_memory(uint32_t address,unsigned bytes){
    if(address<0x02000000u || address>=0x02400000u || bytes>0x02400000u-address)return NULL;
    return locate(0,address,bytes,DEV_R);
}
uint32_t dev_boot_peek_ram(unsigned cpu,uint32_t a,unsigned n){
    require(cpu<2 && (n==1 || n==2 || n==4),"RAM peek arguments");
    const uint8_t* data=locate(cpu,a,n,DEV_R);require(data!=NULL,"unmapped RAM peek");
    uint32_t v=0;for(unsigned i=0;i<n;++i)v|=(uint32_t)data[i]<<(8*i);return v;
}
static unsigned long long trace_bus_start(uint32_t a,unsigned n,unsigned writing,uint32_t value){
    if(!profile || !profile->memory_trace)return ULLONG_MAX;
    unsigned long long serial=memory_bus_count++;DevTraceBus* row=&memory_buses[serial%512];
    *row=(DevTraceBus){0};row->step=steps;row->cpu=active;row->width=n;row->writing=writing;row->device=dma_bus;
    row->pc=g_cpu.R[15];row->address=a;row->value=value;row->backing=UINT_MAX;
    size_t span=0;uint8_t* p=dma_bus?NULL:dev_cp15_resolve(&cp15,active,a,writing?DEV_DATA_WRITE:DEV_DATA_READ,&span);
    if(p){
        uintptr_t pointer=(uintptr_t)p,start=(uintptr_t)cp15.itcm;
        if(pointer>=start && pointer-start<sizeof(cp15.itcm)){row->kind=1;row->offset=(uint32_t)(pointer-start);}
        else{row->kind=2;row->offset=(uint32_t)(pointer-(uintptr_t)cp15.dtcm);}
    }else{
        p=locate(active,a,1,writing?DEV_W:DEV_R);
        if(p){
            row->kind=3;
            for(unsigned i=0;i<profile->ram_count;++i){uintptr_t pointer=(uintptr_t)p,start=(uintptr_t)memory[i];
                if(pointer>=start && pointer-start<profile->ram[i].size){row->backing=i;row->offset=(uint32_t)(pointer-start);break;}}
        }else row->kind=a>=0x04000000u && a<0x05000000u?4u:a>=0x05000000u && a<0x08000000u?5u:6u;
    }
    if(watch_window_active && watch_bus_count<4608)watch_buses[watch_bus_count++]=*row;
    return serial;
}
static void trace_bus_finish(unsigned long long serial,uint32_t value){
    if(serial==ULLONG_MAX)return;
    DevTraceBus* row=&memory_buses[serial%512];row->complete=1;row->value=value;
    if(watch_window_active && serial>=watch_bus_first && serial-watch_bus_first<watch_bus_count){
        DevTraceBus* saved=&watch_buses[serial-watch_bus_first];saved->complete=1;saved->value=value;
    }
}
static uint32_t trace_word_value(void){
    uint32_t value=0;for(unsigned i=0;i<4;++i)value|=(uint32_t)memory_watch_pointer[i]<<(8*i);return value;
}
static unsigned long long trace_word_start(unsigned source,unsigned cpu,uint32_t pc,uint32_t address,const uint8_t* physical,size_t width){
    if(!memory_watch_ready || !physical || !width)return ULLONG_MAX;
    if(profile->memory_watch_reads && source<4)return ULLONG_MAX;
    uintptr_t first=(uintptr_t)physical,target=(uintptr_t)memory_watch_pointer;
    if(first>UINTPTR_MAX-width || !(first<target+4 && target<first+width))return ULLONG_MAX;
    unsigned long long serial=memory_watch_count++;DevTraceWatch* row=&memory_writes[serial%128];
    *row=(DevTraceWatch){0};row->step=steps;row->cpu=cpu;row->source=source;row->pc=pc;row->address=address;
    row->width=(uint32_t)width;row->before=row->after=trace_word_value();
    if(profile->memory_watch_trigger && memory_watch_count==profile->memory_watch_trigger){
        watch_instruction_count=memory_instruction_count<64?(unsigned)memory_instruction_count:64;
        for(unsigned i=0;i<watch_instruction_count;++i)watch_instructions[i]=memory_instructions[(memory_instruction_count-watch_instruction_count+i)%128];
        watch_bus_count=memory_bus_count<512?(unsigned)memory_bus_count:512;watch_bus_first=memory_bus_count-watch_bus_count;
        for(unsigned i=0;i<watch_bus_count;++i)watch_buses[i]=memory_buses[(watch_bus_first+i)%512];
        watch_window_active=1;
    }
    return serial;
}
static void trace_word_finish(unsigned long long serial){
    if(serial==ULLONG_MAX)return;
    DevTraceWatch* row=&memory_writes[serial%128];row->after=trace_word_value();row->complete=1;
}
static unsigned long long trace_word_bus(unsigned long long serial){
    if(serial==ULLONG_MAX || !memory_watch_ready)return ULLONG_MAX;
    const DevTraceBus* row=&memory_buses[serial%512];const uint8_t* physical=NULL;
    if((profile->memory_watch_reads!=0)==(row->writing!=0))return ULLONG_MAX;
    if(row->kind==1)physical=cp15.itcm+row->offset;
    else if(row->kind==2)physical=cp15.dtcm+row->offset;
    else if(row->kind==3 && row->backing<profile->ram_count)physical=memory[row->backing]+row->offset;
    unsigned source=row->writing?(row->device?3u:2u):(row->device?5u:4u);
    return trace_word_start(source,row->cpu,row->pc,row->address,physical,row->width);
}
static void dump_memory_trace(void){
    unsigned count=memory_instruction_count<128?(unsigned)memory_instruction_count:128;
    fprintf(stderr,"DEV_MEMORY_TRACE_BEGIN instructions=%u buses=%u\n",count,memory_bus_count<512?(unsigned)memory_bus_count:512);
    for(unsigned j=0;j<count;++j){const DevTraceInstruction* row=&memory_instructions[(memory_instruction_count-count+j)%128];
        fprintf(stderr,"TRACE_INSN step=%llu cpu=%u cpsr=%08x cp15=%08x dtcm=%08x itcm=%08x wram=%u",row->step,row->cpu,row->status,row->control,row->region[0],row->region[1],row->wram);
        for(unsigned r=0;r<16;++r)fprintf(stderr," r%u=%08x",r,row->regs[r]);
        fputc('\n',stderr);
    }
    count=memory_bus_count<512?(unsigned)memory_bus_count:512;
    for(unsigned j=0;j<count;++j){const DevTraceBus* row=&memory_buses[(memory_bus_count-count+j)%512];
        fprintf(stderr,"TRACE_BUS step=%llu cpu=%u pc=%08x address=%08x width=%u write=%u value=%08x complete=%u device=%u kind=%u backing=%u offset=%08x\n",
            row->step,row->cpu,row->pc,row->address,row->width,row->writing,row->value,row->complete,row->device,row->kind,row->backing,row->offset);
    }
    fputs("DEV_MEMORY_TRACE_END\n",stderr);
    if(memory_watch_ready){
        fprintf(stderr,"DEV_WORD_WATCH_BEGIN kind=%u backing=%u offset=%08x initial=%08x current=%08x writes=%llu reads=%llu\n",
            profile->memory_watch_kind,profile->memory_watch_backing,profile->memory_watch_offset,memory_watch_initial,trace_word_value(),profile->memory_watch_reads?0:memory_watch_count,profile->memory_watch_reads?memory_watch_count:0);
        count=memory_watch_count<128?(unsigned)memory_watch_count:128;
        for(unsigned j=0;j<count;++j){const DevTraceWatch* row=&memory_writes[(memory_watch_count-count+j)%128];
            fprintf(stderr,"%s step=%llu cpu=%u source=%u pc=%08x address=%08x width=%u before=%08x after=%08x complete=%u\n",
                row->source>=4?"WATCH_READ":"WATCH_WRITE",row->step,row->cpu,row->source,row->pc,row->address,row->width,row->before,row->after,row->complete);
        }
        fputs("DEV_WORD_WATCH_END\n",stderr);
    }
    if(watch_window_active){
        fprintf(stderr,"DEV_WATCH_WINDOW_BEGIN instructions=%u buses=%u trigger_hit=%u\n",watch_instruction_count,watch_bus_count,profile->memory_watch_trigger);
        for(unsigned i=0;i<watch_instruction_count;++i){const DevTraceInstruction* row=&watch_instructions[i];
            fprintf(stderr,"WINDOW_INSN step=%llu cpu=%u cpsr=%08x cp15=%08x dtcm=%08x itcm=%08x wram=%u",row->step,row->cpu,row->status,row->control,row->region[0],row->region[1],row->wram);
            for(unsigned r=0;r<16;++r)fprintf(stderr," r%u=%08x",r,row->regs[r]);
            fputc('\n',stderr);
        }
        for(unsigned i=0;i<watch_bus_count;++i){const DevTraceBus* row=&watch_buses[i];
            fprintf(stderr,"WINDOW_BUS step=%llu cpu=%u pc=%08x address=%08x width=%u write=%u value=%08x complete=%u device=%u kind=%u backing=%u offset=%08x\n",
                row->step,row->cpu,row->pc,row->address,row->width,row->writing,row->value,row->complete,row->device,row->kind,row->backing,row->offset);
        }
        fputs("DEV_WATCH_WINDOW_END\n",stderr);
    }
}
static void check_ipc(IvaliceIpcResult result,int writing){
    if(result==IVALICE_IPC_OK)return;
    fprintf(stderr,"  IPC result=%u events=%u limit=%u sync=%08x,%08x queue=%u,%u cpu_steps=%llu,%llu\n",
            (unsigned)result,ipc.events,ipc.event_limit,ipc.sync[0],ipc.sync[1],ipc.count[0],ipc.count[1],
            (unsigned long long)g_insn_count[0],(unsigned long long)g_insn_count[1]);
    dev_fail(result==IVALICE_IPC_LIMIT?"IPC event limit":result==IVALICE_IPC_UNKNOWN_STATE?"unknown IPC state":
             result==IVALICE_IPC_INVALID_STATE?"invalid IPC state":writing?"unsupported MMIO write":"unsupported MMIO read");
}
static void check_dma(DevDmaResult result){
    require(result==DEV_DMA_OK,result==DEV_DMA_TRIGGER?"DMA timed trigger unavailable":result==DEV_DMA_SOURCE_MODE?"DMA source mode unsupported":"DMA register access unsupported");
}
static void check_card(DevCardResult result){
    require(result==DEV_CARD_OK,result==DEV_CARD_SOURCE?"cartridge source unavailable":result==DEV_CARD_COMMAND?"cartridge command unavailable":
        result==DEV_CARD_BUSY?"cartridge transfer busy":result==DEV_CARD_MODE?"cartridge serial/write mode unavailable":
        result==DEV_CARD_CLOCK?"cartridge clock moved backwards":result==DEV_CARD_SAVE_COMMAND?"save EEPROM command unavailable":"cartridge register access unsupported");
}
static void card_sync(void){if(card.time<card_seen)check_card(dev_card_advance(&card,card_seen));}
/* A chip-select release can start the save backend's 33514-tick program cycle
 * from this clock; keep eager advances until that deadline has been processed. */
static void card_hold(void){card_hold_until=card.time>UINT64_MAX-33514u?UINT64_MAX:card.time+33514u;}
static int card_idle(void){return !card.busy && !card.serial_busy && card.time>=card_hold_until;}
static void wifi_sync(void){if(wifi.time<wifi_seen)check_wifi(dev_wifi_advance(&wifi,wifi_seen));}
static void check_rtc(DevRtcResult result){
    if(result==DEV_RTC_OK)return;
    fprintf(stderr,"  RTC command=%02x phase=%u byte=%u\n",rtc.command,rtc.phase,rtc.index);
    dev_fail(result==DEV_RTC_COMMAND?"RTC command unavailable":result==DEV_RTC_DIRECTION?"RTC serial direction invalid":
        result==DEV_RTC_DATA?"RTC calendar data invalid":result==DEV_RTC_LENGTH?"RTC transfer length invalid":
        result==DEV_RTC_ALARM?"RTC alarm interrupts unavailable":result==DEV_RTC_TEST?"RTC test mode unavailable":
        result==DEV_RTC_CLOCK?"RTC clock moved backwards":"RTC register access unsupported");
}
static void check_spi(DevSpiResult result){
    if(result==DEV_SPI_OK)return;
    if(result==DEV_SPI_FIRMWARE_DATA)fprintf(stderr,"  SPI firmware byte offset=%06x\n",spi.flash_address);
    dev_fail(result==DEV_SPI_FIRMWARE_DATA?"SPI firmware data unavailable":result==DEV_SPI_FIRMWARE?"SPI firmware transfer unavailable":result==DEV_SPI_TOUCH?"SPI touchscreen transfer unavailable":
             result==DEV_SPI_BUSY?"SPI transfer still busy":result==DEV_SPI_WIDTH?"SPI 16-bit transfer unavailable":
             result==DEV_SPI_CLOCK?"SPI clock invalid":result==DEV_SPI_POWER_OFF?"SPI requested device power off":
             result==DEV_SPI_REGISTER?"SPI power register unsupported":result==DEV_SPI_RESERVED?"SPI device reserved":"SPI register access unsupported");
}
/* ===== Native slice scheduler, part 1 of 2: state, register catch-up, bound =====
 * Opt-in IVALICE_DEV_NATIVE_SLICE=<system ticks> (docs/DESIGN_NATIVE_SLICE_01.md).
 * NATIVE MODE, NOT THE REFERENCE: the chosen CPU retires instructions back to back
 * for up to slice_ticks system ticks, or until a device edge, frame change, halt,
 * geometry stall or stop. Devices advance once, at the slice's first turn (and on
 * every turn while a DMA runs); register accesses catch the accessed device up to
 * the accessing CPU's clock. Off by default: slice_ticks, slice_live and
 * slice_skip_advance then stay 0 and every hook below is skipped. */
static unsigned slice_ticks,slice_skip_advance; /* slice_live: ivalice_bus_store_v1 */
static unsigned slice_run_body(unsigned cpu,int reuse_context);
/* Diagnostic only (IVALICE_DEV_SLICE_TIME=LO-HI, hex ARM9 addresses): host time spent
 * in native slices, split into ARM7 slices, ARM9 slices that start at a PC in
 * [LO, HI], and the other ARM9 slices. It reads the host clock twice per slice
 * and changes nothing the guest can see. */
static unsigned slice_time_on;static uint32_t slice_time_lo,slice_time_hi;
static double slice_time_seconds[3];static unsigned long long slice_time_count[3],slice_time_turns[3];
static uint64_t slice_budget,slice_video_edge;
/* Completed-frame count when the running slice started (slice_run ends the slice when
 * it changes; region blocks must stop there too: dev_region_blocks.inc). */
static uint64_t slice_frame;
static unsigned long long slice_count,slice_turns,slice_skipped,slice_ends[7];
/* Slow frames 2 (docs/DEV_LOG_SLOW_FRAMES_2_20261126.md), with IVALICE_DEV_BLOCKS_CHAIN=1:
 * inside a slice, the region turns of run_one_body leave the CPU context in g_cpu and
 * slice_run_body saves it to contexts[cpu] once, at the slice end. Exact because nothing
 * reads contexts[cpu] while its slice runs (later turns of the slice reuse g_cpu, every
 * other turn path saves or leaves g_cpu unchanged), so at the slice end contexts[cpu] would
 * equal g_cpu anyway; =check keeps the per-turn saves and stops if they differ there.
 * turn_mode_ok: the last CPU mode run_one_body found valid (32: none). */
static unsigned slice_ctx_defer,turn_mode_ok=32u;
/* Sub-options (dev_native_slice.h): halted-CPU jump and the yield hint. */
static unsigned slice_halt_jump,slice_yield_flags,slice_pending_yield,slice_yielded;
/* IVALICE_DEV_FRAME_PROFILE (dev_frame_profile.inc): the largest audio time seen, so that only
 * dev_audio_time calls that can mix a sample are timed. Host-side only. */
static uint64_t fprof_audio_seen;
/* IVALICE_DEV_FRAME_PROFILE_DETAIL=LO-HI: 1 while the guest frame is in [LO, HI]. */
static unsigned fprof_detail,fprof_turn_n;
static void fprof_edge(uint32_t region,uint32_t pc,unsigned thumb);
static void fprof_turn(uint64_t t0,uint64_t t1,uint64_t t2,uint64_t t3,unsigned block,unsigned long long insns);
static void audio_time(uint64_t ticks){
    if(!dev_fprof.on){dev_audio_time(ticks);return;}
    if((ticks>>10)<=(fprof_audio_seen>>10)){if(ticks>fprof_audio_seen)fprof_audio_seen=ticks;dev_audio_time(ticks);return;}
    fprof_audio_seen=ticks;const DevFprofMark mark=dev_fprof_enter();dev_audio_time(ticks);dev_fprof_leave(DEV_FPROF_AUDIO,mark);
}
static unsigned long long slice_halt_hops,slice_halt_hop_ticks,slice_halt_bound[6],slice_halt_busy[3],slice_halt_other_halted;
static DevNativeSliceSpin slice_spin;
static uint64_t slice_now(unsigned cpu){return cpu?cycles[1]:cycles[0]/2;}
/* Halted-CPU jump: the idle hop (system ticks) replacing the reference's 64. */
static uint64_t slice_halt_hop(unsigned cpu){
    if(dma.running_channels)return 64u;
    const uint64_t now=slice_now(cpu);const unsigned other=cpu^1u;
    const uint64_t other_bound=done[other]?UINT64_MAX:halted[other]?timer_deadline[other]:dev_native_slice_budget(slice_now(other),slice_ticks);
    /* A card or SPI transfer in flight caps the hop at one slice (its completion
     * IRQ is then at most one slice late). WiFi has an exact next-event tick. The
     * card's post-write hold needs no cap: status reads catch up on access. */
    const unsigned transfer=card.busy || card.serial_busy || spi.busy;
    const uint64_t cap=transfer?dev_native_slice_budget(now,slice_ticks):UINT64_MAX,radio=dev_wifi_next_event(&wifi);
    const uint64_t busy=radio<cap?radio:cap;
    unsigned which=0;
    const uint64_t hop=dev_native_slice_halt_hop(now,timer_deadline[cpu],raster.next_irq_edge,other_bound,busy,4096u,&which);
    ++slice_halt_hops;slice_halt_hop_ticks+=hop;++slice_halt_bound[which];
    if(which==3 || which==5)slice_halt_busy[transfer?(spi.busy?1:0):2]+=1;
    if(which==2 && halted[other])++slice_halt_other_halted;
    return hop;
}
/* ---- Schedule-changing switches (opt-in, NOT bit-identical to the plain slice schedule;
 * judged against the reference mode: docs/DEV_LOG_EVENT_ORDER_20261125.md) ----
 * IVALICE_DEV_NATIVE_HALT7_SKIP=1: a halted ARM7 that nothing can wake is not given a hop
 *   turn after every ARM9 slice; the ARM9 keeps running until the ARM7's own wake bound or
 *   a pending ARM7 interrupt, then the ARM7 is moved forward in one step (halt7_turn).
 * IVALICE_DEV_NATIVE_CARD_LONG=1: the native card page step (IVALICE_DEV_NATIVE_CARD=1)
 *   may run past the slice budget up to that same ARM7 wake bound while the ARM7 is
 *   halted and nothing else could need service (native_card_exact). */
static unsigned halt7_skip,card_long;
/* getenv; MSVC flags some calls despite _CRT_SECURE_NO_WARNINGS (see dev_region_blocks.inc). */
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable:4996)
#endif
static const char* event_order_env(const char* name){return getenv(name);}
#ifdef _MSC_VER
#pragma warning(pop)
#endif
static unsigned long long halt7_why[DEV_HALT7_WHYS],halt7_catchups,halt7_catch_ticks,card_long_steps,card_long_ticks;
static void halt7_fill(DevNativeHalt7* h){
    h->arm9_now=cycles[0]/2;h->arm7_now=cycles[1];
    h->eligible=halted[1] && !halted[0] && !done[0] && !done[1];
    /* ARM7 DMA (armed channels wait for a device request), the ARM7's SPI, or a card
     * transfer whose completion IRQ or DMA request would go to the ARM7. */
    h->busy=(dma.running_channels&0xF0u) || spi.busy || ((card.busy || card.serial_busy) && (card.transfer_cpu==1 || card.owner==1));
    h->irq=(ipc.interrupt_enable[1]&ipc.interrupt_flags[1])!=0;
    /* Wake sources only the ARM7's own turn (or an exact event time) would deliver: its
     * timers, its enabled raster IRQ edges (the ARM9's slices end at every raster edge, so
     * the ARM9 is never past one that is still unprocessed) and the WiFi event clock. IPC,
     * RTC and card IRQs raised during ARM9 turns show up in IF7 (h->irq). */
    uint64_t b=timer_deadline[1];
    const uint64_t r=dev_native_slice_raster_next_irq(raster.time,raster.control[1],1,ipc.interrupt_enable[1]);if(r<b)b=r;
    const uint64_t w=dev_wifi_next_event(&wifi);if(w<b)b=w;
    h->bound=b;
}
/* The main loop chose the ARM7 (lower clock). 0: run the ARM9 instead; 1: run the ARM7,
 * first moved forward over idle time it would otherwise have hopped through. */
static unsigned halt7_turn(void){
    DevNativeHalt7 h;halt7_fill(&h);uint64_t to=0;unsigned why=0;
    const unsigned skip=dev_native_halt7_skip(&h,&to,&why);++halt7_why[why];
    if(skip)return 0;
    if(to>cycles[1]){
        require(halted[1],"halt7 skip moved a running ARM7");
        ++halt7_catchups;halt7_catch_ticks+=to-cycles[1];halt_ticks[1]+=to-cycles[1];cycles[1]=to;
    }
    return 1;
}
/* Longer native card step: the tick the step may run to beyond the slice budget, or 0. */
static uint64_t card_long_bound(void){
    DevNativeHalt7 h;halt7_fill(&h);
    if(!h.eligible || h.busy || h.irq || dma.running_channels)return 0;
    if((ipc.interrupt_enable[0]&(1u<<21)) && !dev_geometry_idle())return 0; /* GX FIFO IRQ could come */
    return h.bound;
}
/* Bring the accessed device to the accessing CPU's clock, as the eager per-turn
 * advance of the reference would have. During an instruction cycles[] still holds
 * the clock at its start, i.e. the reference turn's clock. Per-CPU devices (timers,
 * math, SPI) therefore read exactly as in the reference; shared ones (card, WiFi,
 * sound) take the running maximum, as the reference's lazy clocks already do. */
static void slice_catch_up(uint32_t a){
    const unsigned cpu=active;const uint64_t now=slice_now(cpu);
    if((slice_yield_flags&DEV_NATIVE_SLICE_YIELD_IPC) && dev_native_slice_ipc_address(a))slice_pending_yield=1;
    if(dev_timer_address(a)){
        /* The timer step of advance_devices, at this clock. timer_sync follows. */
        timer_now[cpu]=now;
        if(timer_now[cpu]<timers.last[cpu] || timer_now[cpu]>=timer_deadline[cpu]){
            uint32_t irq=0;require(dev_timer_advance(&timers,cpu,timer_now[cpu],&irq),"timer clock moved backwards");
            ipc.interrupt_flags[cpu]|=irq;timer_deadline_update(cpu);
        }
    }else if(dev_card_address(a)){if(now>card_seen)card_seen=now;}       /* card_sync follows */
    else if(dev_wifi_address(a)){if(now>wifi_seen)wifi_seen=now;}        /* wifi_sync follows */
    else if(!cpu && dev_math_address(a))require(dev_math_advance(&maths,now),"math clock moved backwards");
    else if(cpu && dev_spi_address(a)){uint32_t irq=0;check_spi(dev_spi_advance(&spi,now,&irq));ipc.interrupt_flags[1]|=irq;}
    else if(cpu && dev_sound_address(a))audio_time(now);
}
/* Yield hint: end the slice once this CPU has touched IPC (or is spinning without
 * writes) and is no longer behind the other CPU, which can then answer. A halted
 * other CPU is worth yielding to only when this CPU has made its IRQ pending. */
static int slice_yield_now(unsigned cpu){
    if((slice_yield_flags&DEV_NATIVE_SLICE_YIELD_SPIN) && dev_native_slice_spin_step(&slice_spin,g_cpu.R[15],slice_writes,steps,4u))slice_pending_yield=1;
    if(!slice_pending_yield)return 0;
    const unsigned other=cpu^1u;
    if(done[other] || slice_now(cpu)<slice_now(other))return 0;
    if(halted[other] && !(ipc.interrupt_enable[other]&ipc.interrupt_flags[other]))return 0;
    slice_yielded=1;return 1;
}
/* Another instruction may run inside the slice only before every device bound. */
static int slice_more(unsigned cpu){
    if(slice_yield_flags && slice_yield_now(cpu))return 0;
    return dev_native_slice_more(slice_now(cpu),slice_budget,timer_deadline[cpu],raster.next_irq_edge,slice_video_edge);
}
static void fprof_finish(void); /* dev_frame_profile.inc */
static void slice_report(void){
    dev_time_sample_finish(); /* IVALICE_DEV_TIME_SAMPLE only */
    fprof_finish();
    if(slice_time_on)fprintf(stderr,"DEV_SLICE_TIME range=%08x-%08x arm9_other=%llu,%llu,%.3f arm9_range=%llu,%llu,%.3f arm7=%llu,%llu,%.3f (slices,turns,host_seconds)\n",
        slice_time_lo,slice_time_hi,slice_time_count[0],slice_time_turns[0],slice_time_seconds[0],slice_time_count[2],slice_time_turns[2],
        slice_time_seconds[2],slice_time_count[1],slice_time_turns[1],slice_time_seconds[1]);
    if(slice_ticks)fprintf(stderr,"DEV_NATIVE_SLICE ticks=%u halt_jump=%u yield=%u slices=%llu turns=%llu skipped_advances=%llu halt_hops=%llu halt_hop_ticks=%llu ends=frame:%llu,budget:%llu,edge:%llu,halt:%llu,stall:%llu,stop:%llu,yield:%llu\n",
        slice_ticks,slice_halt_jump,slice_yield_flags,slice_count,slice_turns,slice_skipped,slice_halt_hops,slice_halt_hop_ticks,
        slice_ends[0],slice_ends[1],slice_ends[2],slice_ends[3],slice_ends[4],slice_ends[5],slice_ends[6]);
    if(halt7_skip || card_long)fprintf(stderr,"DEV_NATIVE_EVENT_ORDER halt7_skip=%u card_long=%u halt7=not_eligible:%llu,busy:%llu,irq:%llu,bound:%llu,skip:%llu catchups=%llu catch_ticks=%llu card_long_steps=%llu card_long_ticks=%llu\n",
        halt7_skip,card_long,halt7_why[0],halt7_why[1],halt7_why[2],halt7_why[3],halt7_why[4],halt7_catchups,halt7_catch_ticks,card_long_steps,card_long_ticks);
    if(slice_halt_jump)fprintf(stderr,"DEV_NATIVE_SLICE_HALT bounds=timer:%llu,raster:%llu,other:%llu,busy:%llu,max:%llu,reached:%llu other_halted=%llu busy_why=card:%llu,spi:%llu,wifi:%llu\n",
        slice_halt_bound[0],slice_halt_bound[1],slice_halt_bound[2],slice_halt_bound[3],slice_halt_bound[4],slice_halt_bound[5],
        slice_halt_other_halted,slice_halt_busy[0],slice_halt_busy[1],slice_halt_busy[2]);
}
/* Write generations (opt-in IVALICE_DEV_NATIVE_GEN=1|check; dev_native_slice.h).
 * Independent of the slice switch, and exact: a cache hit returns the row the
 * full selector would return. "check" also runs the full selector on every hit
 * and stops if they differ (a write path that misses its generation bump). */
#define GEN_ENTRIES 16384u
static unsigned gen_mode;
static uint32_t gen_epoch;
static DevNativeGenTable* gen_table;
static DevNativeGenEntry* gen_cache[2];
static unsigned long long gen_hits,gen_misses,gen_fills,gen_skips;
DEV_FLAT void gen_note_write(const uint8_t* first,const uint8_t* last){if(gen_mode)dev_native_gen_bump(gen_table,first,last);if(rb_fast)rb_note_write(first,last);}
/* Record the host pages that valid_bytes compares for [a, a+n), chunk by chunk
 * exactly as valid_bytes resolves them (selection always runs with dma_bus 0). */
static int gen_add_range(DevNativeGenEntry* e,unsigned cpu,uint32_t a,size_t n){
    if(!n || (uint64_t)n>0x100000000ull-(uint64_t)a)return 0;
    uint64_t current=a;size_t offset=0;
    while(offset<n){
        size_t chunk=n-offset,boundary=0x1000u-((uint32_t)current&0xfffu);
        if(chunk>boundary)chunk=boundary;
        size_t span=0;const uint8_t* bytes=dev_cp15_resolve(&cp15,cpu,(uint32_t)current,DEV_FETCH,&span);
        if(bytes){if(chunk>span)chunk=span;}
        else bytes=locate(cpu,(uint32_t)current,chunk,DEV_R|DEV_X);
        if(!bytes){bytes=view(cpu,(uint32_t)current,DEV_FETCH);chunk=1;}
        if(!bytes || !dev_native_gen_add(e,gen_table,bytes,bytes+chunk-1))return 0;
        offset+=chunk;current+=chunk;
    }
    return 1;
}
static DevNativeSelection full_select(unsigned cpu,uint32_t pc,unsigned thumb,const NdsDispatchEntry** selected){
    return native_index[cpu]?dev_native_select_indexed(native_index[cpu],&profile->banks[cpu],cpu,pc,thumb,valid_bytes,selected):
        dev_native_select(&profile->banks[cpu],cpu,pc,thumb,valid_bytes,selected);
}
static DevNativeSelection gen_select(unsigned cpu,uint32_t pc,unsigned thumb,const NdsDispatchEntry** selected){
    DevNativeGenEntry* e=&gen_cache[cpu][dev_native_gen_index(pc,GEN_ENTRIES)];
    if(dev_native_gen_valid(e,gen_table,pc,thumb,gen_epoch)){
        ++gen_hits;
        if(gen_mode==2){const NdsDispatchEntry* full=NULL;
            if(full_select(cpu,pc,thumb,&full)!=DEV_NATIVE_MATCH || full!=e->selected){
                fprintf(stderr,"  GEN cpu=%u pc=%08x thumb=%u cached=%p full=%p\n",cpu,pc,thumb,e->selected,(const void*)full);
                dev_fail("write generation missed a code write");}}
        *selected=(const NdsDispatchEntry*)e->selected;return DEV_NATIVE_MATCH;
    }
    ++gen_misses;
    const DevNativeSelection result=full_select(cpu,pc,thumb,selected);
    if(result!=DEV_NATIVE_MATCH)return result;
    /* Cache only the first row for this address: an earlier row that failed
     * could start matching after a write the entry does not watch. */
    const NdsDispatchEntry* row=*selected;const DevNativeBank* bank=&profile->banks[cpu];
    if(row!=bank->entries && row[-1].addr==pc && row[-1].thumb==thumb){++gen_skips;return result;}
    const NdsStaticValidation* v=row->validation;
    dev_native_gen_begin(e,pc,thumb,gen_epoch);
    int ok=gen_add_range(e,cpu,v->addr,v->size);
    for(unsigned j=0;ok && j<v->dependency_count;++j)ok=gen_add_range(e,cpu,v->dependencies[j].addr,v->dependencies[j].size);
    if(ok){e->selected=row;++gen_fills;}else{e->selected=NULL;++gen_skips;}
    return result;
}
static void gen_report(void){
    if(gen_mode)fprintf(stderr,"DEV_NATIVE_GEN mode=%s hits=%llu misses=%llu fills=%llu skips=%llu epoch=%u\n",
        gen_mode==2?"check":"1",gen_hits,gen_misses,gen_fills,gen_skips,gen_epoch);
}
/* ===== end of native slice part 1 ===== */
static uint32_t read_bus_core(uint32_t,unsigned);
static void write_bus_core(uint32_t,uint32_t,unsigned);
#define BUS_FAST_INLINE_READS (ivalice_bus_fast_v1.reads) /* tight2 region loads served inline */
#define BUS_FAST_INLINE_WRITES (ivalice_bus_store_v1.writes) /* tight4 region stores served inline */
#define bus_fast_table ivalice_bus_fast_table /* exported: tight2 inline loads read it (dev_region_lean.h) */
#define BUS_FAST_TABLE_LINKAGE
#include "dev_bus_fast.inc"
/* Diagnostic access watches (off by default; change nothing; use in reference
 * mode, since fast paths bypass read_bus/write_bus):
 *   IVALICE_DEV_READ_WATCH=lo:hi[:first:last]   guest reads of [lo,hi)
 *   IVALICE_DEV_WRITE_WATCH=lo:hi[:first:last]  CPU writes to [lo,hi) (not DMA)
 * hex addresses, decimal frames. Each prints, at exit, how often each
 * (cpu, pc, lr) touched the range; lr shows the caller of shared routines. */
typedef struct AccessWatch {
    const char* name;uint32_t lo,hi;uint64_t first,last;unsigned used;unsigned long long missed;
    struct {uint32_t pc,lr,cpu;unsigned long long count;} rows[256];
} AccessWatch;
static AccessWatch read_watch={"READ",0,0,0,0,0,0,{{0,0,0,0}}},write_watch={"WRITE",0,0,0,0,0,0,{{0,0,0,0}}};
static void access_watch_print(const AccessWatch* w){
    if(!w->hi)return;
    fprintf(stderr,"DEV_%s_WATCH range=%08x:%08x frames=%llu:%llu rows=%u missed=%llu\n",w->name,w->lo,w->hi,
        (unsigned long long)w->first,(unsigned long long)w->last,w->used,w->missed);
    for(unsigned i=0;i<w->used;++i)fprintf(stderr,"DEV_%s_WATCH_PC cpu=%u pc=%08x lr=%08x count=%llu\n",
        w->name,w->rows[i].cpu,w->rows[i].pc,w->rows[i].lr,w->rows[i].count);
}
static void access_watch_report(void){access_watch_print(&read_watch);access_watch_print(&write_watch);}
static int access_watch_parse(AccessWatch* w,const char* variable){
    const char* text=getenv(variable);if(!text || !*text)return 0;
    char* end;w->lo=(uint32_t)strtoul(text,&end,16);require(*end==':',"invalid access watch");
    w->hi=(uint32_t)strtoul(end+1,&end,16);require(w->hi>w->lo,"invalid access watch");
    w->last=UINT64_MAX;
    if(*end==':'){w->first=strtoull(end+1,&end,10);require(*end==':',"invalid access watch");w->last=strtoull(end+1,&end,10);}
    require(!*end,"invalid access watch");return 1;
}
static void read_watch_init(void){
    const int r=access_watch_parse(&read_watch,"IVALICE_DEV_READ_WATCH"),w=access_watch_parse(&write_watch,"IVALICE_DEV_WRITE_WATCH");
    if(r || w)atexit(access_watch_report);
}
static void access_watch_hit(AccessWatch* w){
    const uint64_t frame=dev_video_frames();if(frame<w->first || frame>w->last)return;
    const uint32_t pc=g_cpu.R[15],lr=g_cpu.R[14],cpu=(uint32_t)g_nds_active;
    for(unsigned i=0;i<w->used;++i)if(w->rows[i].pc==pc && w->rows[i].lr==lr && w->rows[i].cpu==cpu){++w->rows[i].count;return;}
    if(w->used<256){w->rows[w->used].pc=pc;w->rows[w->used].lr=lr;w->rows[w->used].cpu=cpu;w->rows[w->used++].count=1;}
    else ++w->missed;
}
static uint32_t read_bus(uint32_t a,unsigned n){
    if(read_watch.hi && a<read_watch.hi && a+n>read_watch.lo)access_watch_hit(&read_watch);
    uint32_t fast;if(bus_fast_mode && bus_fast_read(a,n,&fast))return fast; /* opt-in exact RAM fast path */
    unsigned long long serial=trace_bus_start(a,n,0,0),watch=trace_word_bus(serial);
    uint32_t value=read_bus_core(a,n);trace_bus_finish(serial,value);trace_word_finish(watch);return value;
}
static void write_bus(uint32_t a,uint32_t value,unsigned n){
    if(write_watch.hi && a<write_watch.hi && a+n>write_watch.lo && !dma_bus)access_watch_hit(&write_watch);
    if(bus_fast_mode && bus_fast_write(a,value,n))return; /* opt-in exact RAM fast path */
    unsigned long long serial=trace_bus_start(a,n,1,value),watch=trace_word_bus(serial);
    write_bus_core(a,value,n);trace_bus_finish(serial,value);trace_word_finish(watch);
}
static uint32_t read_bus_core(uint32_t a,unsigned n){
    last_bus_address=a;last_bus_width=n;last_bus_write=0;last_bus_value=0;
    require((uint64_t)a+n<=0x100000000ull,"bus address wrap");
    /* Valid TCM windows and RAM mirrors have 4 KiB-aligned boundaries.
     * Resolve a whole read only inside one page and one physical region. */
    if ((n == 2 || n == 4) && a < 0x04000000u && (a & 0xfffu) + n <= 0x1000u) {
        size_t span = 0;
        uint8_t* data = dma_bus ? NULL : dev_cp15_resolve(&cp15, active, a, DEV_DATA_READ, &span);
        if (data) {
            if (span < n) data = NULL;
        } else {
            data = locate(active, a, n, DEV_R);
        }
        if (data) {
            uint32_t value = 0;
            for (unsigned i = 0; i < n; ++i) value |= (uint32_t)data[i] << (8 * i);
            return value;
        }
    }
    uint8_t* bytes[4];unsigned mapped=0;
    if(!bus_fast_device(0,a,n)){ /* a remembered device page: every lookup would answer NULL */
        for(unsigned i=0;i<n;++i){bytes[i]=view(active,a+i,DEV_DATA_READ);mapped+=bytes[i]!=NULL;}
        bus_device_checked(0,a,n,mapped);
    }
    if(mapped){require(mapped==n,"partial memory read");uint32_t v=0;for(unsigned i=0;i<n;++i)v|=(uint32_t)*bytes[i]<<(8*i);return v;}
    ivalice_region_lean_v1.ok=0; /* lean region boundary: a device read may raise an IRQ, start a DMA or move a bound */
    if(!active && a>=0xffff0000u)dev_fail("BIOS memory unavailable");
    if(a<0x04000000u)dev_fail("unmapped memory (WRAM/TCM unavailable)");
    if(slice_live)slice_catch_up(a); /* native slice only */
    if(dev_raster_address(a)){uint32_t v=0;require(dev_raster_read(&raster,active,a,n,&v),"raster register access unsupported");return v;}
    if(a>=0x04000240 && (uint64_t)a+n<=(active?0x04000244ull:0x0400024cull)){
        require((n==1 || n==2 || n==4) && !(a&(n-1u)),"invalid VRAM control read");
        uint32_t value=0;
        for(unsigned i=0;i<n;++i){uint32_t b=a+i;unsigned byte=0;
            if((!active && b==0x04000247) || (active && b==0x04000241))byte=wram_control;
            else if(!active || b==0x04000240)byte=dev_video_read(active,b,1);
            value|=byte<<(8*i);
        }
        return value;
    }
    if(dev_video_address(active,a))return dev_video_read(active,a,n);
    if(profile->ds_wram && (a==0x04000247 || (a==0x04000241 && active==1))){
        require(n==1 && ((a==0x04000247 && active==0) || (a==0x04000241 && active==1)),"unsupported WRAM status read");return wram_control;
    }
    uint32_t v=0;
    if(dev_geometry_address(active,a)){ /* rb_exit: video time may end a frame */
        rb_exit=1;const DevFprofMark mark=dev_fprof_enter();dev_video_time(active?cycles[1]:cycles[0]/2);
        v=dev_geometry_read(a,n);dev_fprof_leave(DEV_FPROF_GX_MMIO,mark);return v;
    }
    if(dev_card_address(a)){card_sync();check_card(dev_card_read(&card,active,a,n,&v));return v;}
    if(dev_wifi_address(a)){wifi_sync();check_wifi(dev_wifi_read(&wifi,active,a,n,&v));return v;}
    if(profile->empty_gba_slot && a>=0x08000000 && (uint64_t)a+n<=0x0b000000ull){
        if(((exmem.shared>>7)&1u)!=active)return 0;
        unsigned timing=(exmem.local_timing[active]>>2)&3u;
        for(unsigned i=0;i<n;++i){uint32_t b=a+i;
            uint32_t half=b>=0x0a000000 || timing==3?0xffffu:(b>>1)&0xffffu;
            /* Documented timing0 example; actual electrical garbage can vary. */
            if(b<0x0a000000 && !timing)half|=0xfe08u;
            v|=((half>>((b&1u)*8))&0xffu)<<(i*8);
        }
        return v;
    }
    if(a>=0x04000300 && a<0x04000304){
        require((n==1 || n==2 || n==4) && !(a&(n-1)) && (a&3u)+n<=4,"post register access unsupported");
        return a==0x04000300?post_flag[active]:0;
    }
    if(dev_dma_address(a)){check_dma(dev_dma_read(&dma,active,a,n,&v));return v;}
    if(dev_rtc_address(a)){check_rtc(dev_rtc_read(&rtc,active,a,n,&v));return v;}
    if(dev_input_address(a)){
        input.pen_irq_low=(uint8_t)dev_spi_pen_irq_low(&spi);
        require(dev_input_read(&input,active,a,n,&v),"input register access unsupported");
        if((host_window || input_replay.count) && input.buttons){
            DevInput released=input;released.buttons=0;uint32_t idle=0;
            require(dev_input_read(&released,active,a,n,&idle),"input idle comparison unavailable");
            if(v!=idle)++window_pressed_reads;
        }
        if(active && a==0x04000134 && !(input.rcnt&0x40u))v=(v&~4u)|(dev_rtc_irq_low(&rtc)?0u:4u);
        return v;
    }
    if(dev_timer_address(a)){timer_sync(active);require(dev_timer_read(&timers,active,a,n,&v),"timer register access unsupported");return v;}
    if(active && dev_sound_address(a)){require(dev_audio_read(active,a,n,&v),"sound register access unsupported");return v;}
    if(dev_math_address(a)){require(dev_math_read(&maths,active,a,n,&v),"math register access unsupported");return v;}
    if(dev_spi_address(a)){check_spi(dev_spi_read(&spi,active,a,n,&v));return v;}
    if(active && a==0x04000206){
        require(n==2,"WiFi wait register access unsupported");uint32_t power=0;
        require(dev_audio_read(1,0x04000304,2,&power),"sound power read unavailable");return (power&2u)?wifi_wait:0;
    }
    if(a==IVALICE_EXMEM_ADDRESS){require(ivalice_exmem_read(&exmem,active,a,n,&v)==IVALICE_EXMEM_OK,"unsupported EXMEM read");return v;}
    ipc_session_room();check_ipc(ivalice_ipc_read(&ipc,active,a,n,&v),0);return v;
}
static void write_bus_core(uint32_t a,uint32_t v,unsigned n){
    last_bus_address=a;last_bus_width=n;last_bus_write=1;last_bus_value=v;
    if(slice_live)++slice_writes; /* native slice spin detector only */
    require(n==1 || n==2 || n==4,"invalid bus write width");
    require((uint64_t)a+n<=0x100000000ull,"bus address wrap");
    uint8_t* bytes[4];unsigned mapped=0;
    if(!bus_fast_device(1,a,n)){ /* a remembered device page: every lookup would answer NULL */
        for(unsigned i=0;i<n;++i){bytes[i]=view(active,a+i,DEV_DATA_WRITE);mapped+=bytes[i]!=NULL;}
        bus_device_checked(1,a,n,mapped);
    }
    if(mapped){
        require(mapped==n,"partial memory write");
        /* Development-only coherent writes. Every next entry revalidates fetch
         * bytes and dependencies, including after copying code/remapping TCM. */
        for(unsigned i=0;i<n;++i)*bytes[i]=(uint8_t)(v>>(8*i));
        gen_note_write(bytes[0],bytes[n-1]); /* write generations only */
        return;
    }
    /* An otherwise unmapped write inside the ARM7's 16 KiB boot ROM is ignored. */
    if(active==1 && (uint64_t)a+n<=0x4000u)return;
    if(a<0x04000000u)dev_fail("unmapped or read-only memory (WRAM/TCM unavailable)");
    if(slice_live)slice_catch_up(a); /* native slice only */
    rb_exit=1; /* region blocks: any MMIO write ends the running block */
    ++mmio_writes;
    if(dev_wifi_address(a)){wifi_sync();check_wifi(dev_wifi_write(&wifi,active,a,n,v));return;}
    if(dev_raster_address(a)){require(a<0x04000006 && n!=4,"VCOUNT synchronization writes unavailable");require(dev_raster_write(&raster,active,a,n,v),"raster register access unsupported");return;}
    if(active && dev_sound_address(a)){
        require(dev_audio_write(active,a,n,v),"sound register access unsupported");
        if(a>=0x04000304 && a<0x04000308){uint32_t power=0;require(dev_audio_read(1,0x04000304,2,&power),"sound power read unavailable");wifi_sync();dev_wifi_power(&wifi,power&2u);}
        return;
    }
    if(dev_math_address(a)){require(dev_math_write(&maths,active,a,n,v),"math register access unsupported");return;}
    if(dev_geometry_address(active,a)){
        const DevFprofMark mark=dev_fprof_enter();dev_video_time(active?cycles[1]:cycles[0]/2);dev_geometry_write(a,v,n);
        dev_fprof_leave(DEV_FPROF_GX_MMIO,mark);return;
    }
    if(dev_card_address(a)){card_sync();check_card(dev_card_write(&card,active,a,n,v));card_hold();return;}
    if(dev_spi_address(a)){check_spi(dev_spi_write(&spi,active,a,n,v));return;}
    if(profile->empty_gba_slot && a>=0x08000000 && (uint64_t)a+n<=0x0b000000ull)return;
    if(a>=0x04000300 && a<0x04000304){
        require((n==1 || n==2 || n==4) && !(a&(n-1)) && (a&3u)+n<=4,"post register access unsupported");
        unsigned halt=a==0x04000301?v:a==0x04000300 && n>=2?v>>8:0;
        if(active && (halt&0xc0u)){
            require((halt&0xc0u)==0x80,"ARM7 sleep/GBA mode unavailable");halt_cpu();
        }
        /* ARM7 writes require actual BIOS execution, unavailable here. */
        if(!active && a==0x04000300)post_flag[0]=(post_flag[0]&1u)|(v&3u);
        return;
    }
    if(dev_rtc_address(a)){check_rtc(dev_rtc_write(&rtc,active,a,n,v));return;}
    if(dev_input_address(a)){require(dev_input_write(&input,active,a,n,v),"input register access unsupported");return;}
    if(dev_timer_address(a)){timer_sync(active);require(dev_timer_write(&timers,active,a,n,v),"timer register access unsupported");timer_deadline_update(active);return;}
    if(dev_dma_address(a)){
        require(!dma_bus || a>=0x040000e0,"DMA cannot reprogram its controller");
        check_dma(dev_dma_write(&dma,active,a,n,v));
        if(!dev_geometry_enabled())for(unsigned c=0;c<4;++c)require(!dma.channel[active][c].running || !dma.channel[active][c].geometry,"geometry DMA backend unavailable");
        return;
    }
    if(!active && a>=0x04000240 && (uint64_t)a+n<=0x0400024cull){
        require((n==1 || n==2 || n==4) && !(a&(n-1u)),"invalid VRAM control write");
        for(unsigned i=0;i<n;++i){uint32_t b=a+i;unsigned byte=(v>>(8*i))&0xffu;
            if(b==0x04000247){if(wram_control!=(byte&3u)){++rb_map_epoch;bus_fast_flush();++gen_epoch;}wram_control=byte&3u;}else dev_video_write(0,b,byte,1);
        }
        return;
    }
    if(dev_video_address(active,a)){dev_video_write(active,a,v,n);return;}
    if(active && a==0x04000206){
        require(n==2,"WiFi wait register access unsupported");uint32_t power=0;
        require(dev_audio_read(1,0x04000304,2,&power),"sound power read unavailable");if(power&2u)wifi_wait=v&0x3fu;return;
    }
    if(a==IVALICE_EXMEM_ADDRESS){
        require(ivalice_exmem_validate(&exmem)==IVALICE_EXMEM_OK && exmem.profile==IVALICE_EXMEM_DS_IDLE_V1 && n==2 && v<=0xffff,"unsupported EXMEM write");
        if(!active){
            require(!((v^exmem.shared)&0x6000u),"EXMEM physical RAM mode change unsupported");
            card_sync();check_card(dev_card_owner(&card,(v>>11)&1u));
            exmem.shared=(exmem.shared&0x6000u)|(v&0x8880u);
        }
        exmem.local_timing[active]=v&0x7fu;return;
    }
    ipc_session_room();check_ipc(ivalice_ipc_write_raw(&ipc,active,a,n,v),1);
    if(dev_geometry_enabled())ipc.interrupt_flags[0]=(ipc.interrupt_flags[0]&~(1u<<21))|dev_geometry_irq();
}
uint32_t dev_boot_device_read32(unsigned cpu,uint32_t a){
    require(cpu<2,"invalid device bus CPU");
    unsigned saved=active,saved_dma=dma_bus;NdsCpu saved_nds=g_nds_active;
    active=cpu;g_nds_active=(NdsCpu)cpu;dma_bus=1;
    uint32_t value=read_bus(a,4);
    active=saved;g_nds_active=saved_nds;dma_bus=saved_dma;return value;
}
void dev_boot_device_write32(unsigned cpu,uint32_t a,uint32_t value){
    require(cpu<2,"invalid device bus CPU");
    unsigned saved=active,saved_dma=dma_bus;NdsCpu saved_nds=g_nds_active;
    active=cpu;g_nds_active=(NdsCpu)cpu;dma_bus=1;write_bus(a,value,4);
    active=saved;g_nds_active=saved_nds;dma_bus=saved_dma;
}
/* Every guest load or store that is not served inline ends here. A RAM page the bus fast
 * path already remembers is served by the flat copy of its mode-1 branch (dev_bus_fast.inc:
 * same effects, one call); everything else takes read_bus / write_bus as before. */
uint8_t bus_read_u8_slow(uint32_t a){uint32_t v;if(bus_fast_load_at(a,1,&v))return (uint8_t)v;return (uint8_t)read_bus(a,1);}
uint16_t bus_read_u16_slow(uint32_t a){uint32_t v;if(bus_fast_load_at(a,2,&v))return (uint16_t)v;return (uint16_t)read_bus(a,2);}
uint32_t bus_read_u32_slow(uint32_t a){uint32_t v;if(bus_fast_load_at(a,4,&v))return v;return read_bus(a,4);}
void bus_write_u8_slow(uint32_t a,uint8_t v){if(!bus_fast_store(a,v,1))write_bus(a,v,1);}
void bus_write_u16_slow(uint32_t a,uint16_t v){if(!bus_fast_store(a,v,2))write_bus(a,v,2);}
void bus_write_u32_slow(uint32_t a,uint32_t v){if(!bus_fast_store(a,v,4))write_bus(a,v,4);}
/* Opt-in observation, IVALICE_DEV_COUNT_MISALIGNED_H=1 (docs/DEV_LOG_MISALIGNED_HALFWORD_20261124.md).
 * Before each guest instruction, decode it from guest memory and, if it is an
 * LDRH, LDRSH or STRH that will execute with an odd address, count it and log
 * the first 16. The pinned translator lowers a misaligned LDRH/LDRSH with the
 * ARMv4 (ARM7TDMI) results; the ARM9 (ARM946E-S) reads the aligned halfword.
 * The log shows both values. Reads only; guest state is never changed. */
static int misaligned_h_enabled=-1;
static unsigned long long misaligned_h_count[2][3],misaligned_h_differs[2],misaligned_h_seen[2][3];
static struct {unsigned long long step;unsigned cpu,thumb,kind,known;uint32_t pc,insn,address,half,arm9,translated;} misaligned_h_first[16];
static unsigned misaligned_h_logged;
static int misaligned_h_byte(unsigned cpu,uint32_t a,DevAccess access,uint8_t* out){
    const uint8_t* p=view(cpu,a,access);if(!p)return 0;*out=*p;return 1;
}
static int misaligned_h_cond(uint32_t cpsr,unsigned cond){
    const unsigned n=(cpsr>>31)&1u,z=(cpsr>>30)&1u,c=(cpsr>>29)&1u,v=(cpsr>>28)&1u;
    switch(cond){
    case 0:return z;case 1:return !z;case 2:return c;case 3:return !c;case 4:return n;case 5:return !n;
    case 6:return v;case 7:return !v;case 8:return c&&!z;case 9:return !c||z;case 10:return n==v;case 11:return n!=v;
    case 12:return !z&&n==v;case 13:return z||n!=v;case 14:return 1;default:return 0;
    }
}
static void misaligned_h_note(void){
    const unsigned cpu=active,thumb=(g_cpu.cpsr>>5)&1u;const uint32_t pc=g_cpu.R[15];
    uint8_t b[4];unsigned kind=3;uint32_t insn=0,ea=0;
    for(unsigned i=0;i<(thumb?2u:4u);++i)if(!misaligned_h_byte(cpu,pc+i,DEV_FETCH,&b[i]))return;
    if(thumb){
        insn=(uint32_t)b[0]|((uint32_t)b[1]<<8);
        if((insn&0xF200u)==0x5200u){ /* LDRH/LDRSH/STRH Rd,[Rb,Ro] (LDRSB excluded) */
            const unsigned op=(insn>>10)&3u;if(op==1u)return;
            kind=op==0u?2u:op==2u?0u:1u;ea=g_cpu.R[(insn>>3)&7u]+g_cpu.R[(insn>>6)&7u];
        }else if((insn&0xF000u)==0x8000u){ /* LDRH/STRH Rd,[Rb,#imm] */
            kind=(insn&0x800u)?0u:2u;ea=g_cpu.R[(insn>>3)&7u]+((insn>>6)&31u)*2u;
        }else return;
    }else{
        insn=(uint32_t)b[0]|((uint32_t)b[1]<<8)|((uint32_t)b[2]<<16)|((uint32_t)b[3]<<24);
        if((insn&0x0E000090u)!=0x00000090u || !(insn&0x60u))return;
        const unsigned load=(insn>>20)&1u,sh=(insn>>5)&3u;
        if(load)kind=sh==1u?0u:sh==3u?1u:3u;else kind=sh==1u?2u:3u;
        if(kind==3u || !misaligned_h_cond(g_cpu.cpsr,insn>>28))return;
        const unsigned rn=(insn>>16)&15u;const uint32_t base=rn==15u?pc+8u:g_cpu.R[rn];
        const uint32_t off=(insn&(1u<<22))?(((insn>>4)&0xF0u)|(insn&15u)):g_cpu.R[insn&15u];
        ea=(insn&(1u<<24))?((insn&(1u<<23))?base+off:base-off):base;
    }
    ++misaligned_h_seen[cpu][kind]; /* positive control: every executed halfword access */
    if(!(ea&1u))return;
    ++misaligned_h_count[cpu][kind];
    uint8_t lo=0,hi=0;const unsigned known=misaligned_h_byte(cpu,ea&~1u,DEV_DATA_READ,&lo) && misaligned_h_byte(cpu,ea,DEV_DATA_READ,&hi);
    const uint32_t half=(uint32_t)lo|((uint32_t)hi<<8);uint32_t arm9=0,translated=0;
    if(kind==0u){arm9=half;translated=(half>>8)|(half<<24);}
    else if(kind==1u){arm9=(uint32_t)(int32_t)(int16_t)half;translated=(uint32_t)(int32_t)(int8_t)hi;}
    if(known && kind!=2u && arm9!=translated)++misaligned_h_differs[cpu];
    if(misaligned_h_logged<16u){
        misaligned_h_first[misaligned_h_logged].step=steps;misaligned_h_first[misaligned_h_logged].cpu=cpu;
        misaligned_h_first[misaligned_h_logged].thumb=thumb;misaligned_h_first[misaligned_h_logged].kind=kind;
        misaligned_h_first[misaligned_h_logged].known=known;misaligned_h_first[misaligned_h_logged].pc=pc;
        misaligned_h_first[misaligned_h_logged].insn=insn;misaligned_h_first[misaligned_h_logged].address=ea;
        misaligned_h_first[misaligned_h_logged].half=half;misaligned_h_first[misaligned_h_logged].arm9=arm9;
        misaligned_h_first[misaligned_h_logged].translated=translated;++misaligned_h_logged;
    }
}
static void misaligned_h_report(void){
    static const char* names[3]={"LDRH","LDRSH","STRH"};
    if(misaligned_h_enabled!=1)return;
    for(unsigned cpu=0;cpu<2;++cpu)fprintf(stderr,"DEV_MISALIGNED_H cpu=%s ldrh=%llu ldrsh=%llu strh=%llu load_value_differs=%llu executed_ldrh=%llu executed_ldrsh=%llu executed_strh=%llu\n",
        cpu?"ARM7":"ARM9",misaligned_h_count[cpu][0],misaligned_h_count[cpu][1],misaligned_h_count[cpu][2],misaligned_h_differs[cpu],
        misaligned_h_seen[cpu][0],misaligned_h_seen[cpu][1],misaligned_h_seen[cpu][2]);
    for(unsigned i=0;i<misaligned_h_logged;++i)fprintf(stderr,
        "DEV_MISALIGNED_H_FIRST n=%u step=%llu cpu=%s pc=%08x mode=%s insn=%08x op=%s address=%08x memory_known=%u halfword=%04x arm9_value=%08x translated_value=%08x\n",
        i,misaligned_h_first[i].step,misaligned_h_first[i].cpu?"ARM7":"ARM9",misaligned_h_first[i].pc,misaligned_h_first[i].thumb?"Thumb":"ARM",
        misaligned_h_first[i].insn,names[misaligned_h_first[i].kind],misaligned_h_first[i].address,misaligned_h_first[i].known,
        misaligned_h_first[i].half,misaligned_h_first[i].arm9,misaligned_h_first[i].translated);
}
/* Tight region prologue (dev_region_lean.h, ivalice_tight_pre): while steps <
 * ivalice_tight_step_end a region instruction skips
 *     if (runtime_should_yield()) return; ++g_insn_count[..];
 *     if (g_insn_hook_armed) runtime_insn_slow(); _code = nds_code_numc(pc, k);
 * and does only the count, the ring entry, steps / thumb_steps and unwinding inline,
 * with _code = k & 0xFF. That is exactly what those statements do when:
 * - should_yield is false: the clock is below g_nds_fast_limit. Checked here for both
 *   the current clock and the CPU's committed clock (a region's first prologue runs at
 *   cycles[cpu]). Every later prologue of the same region run follows either a tight or
 *   lean fast continue (clock < cycle_limit <= g_nds_fast_limit, rb_lean_arm) or a full
 *   continue, which calls rb_lean_arm and so publishes again; chaining publishes too;
 * - g_insn_hook_armed is set (also: every prologue then sets g_nds_unwinding, so no
 *   boundary is skipped), and runtime_insn_slow passes its limit check, takes no
 *   watchdog sample (steps % 1024 != 0), and has no memory trace or misaligned-halfword
 *   counting to do: the bound is min(limit, steps rounded up to a multiple of 1024)
 *   computed from steps now; steps only grows, so every later steps below it is below
 *   the limit and not a multiple of 1024;
 * - nds_code_numc's timing generations agree, with no ITCM code window and class shift
 *   0 (then it stores the PC and returns k & 0xFF). Nothing in this executable writes
 *   those globals after boot; a new writer must clear ivalice_tight_step_end.
 * Publishing 0 is always safe (the original statements run). */
DEV_FLAT void tight_publish(unsigned cpu){ /* force-inlined (slow frames 2): every region entry and chain hop calls it */
    unsigned long long end=0;
    if(rb_lean && g_insn_hook_armed && !profile->memory_trace && misaligned_h_enabled==0 &&
       g_runtime_cycles<g_nds_fast_limit && cycles[cpu]<g_nds_fast_limit &&
       g_arm9_code_pub_gen==g_cp15_timing_generation && !g_arm9_itcm_code_limit && !g_arm9_code_class_shift){
        end=(steps+1023u)&~1023ull;
        if(end>limit)end=limit;
    }
    ivalice_tight_step_end=end;
}
void runtime_insn_slow(void){
    require(steps<limit,"instruction limit");
    if(misaligned_h_enabled){
        if(misaligned_h_enabled<0){const char* o=getenv("IVALICE_DEV_COUNT_MISALIGNED_H");misaligned_h_enabled=o && !strcmp(o,"1");}
        if(misaligned_h_enabled)misaligned_h_note();
    }
    // Sample host time at most1024 native entries apart. Every instruction
    // still checks its entry limit and existing live-code validation path;
    // long helpers, DMA, IRQ/HALT and geometry retain their own wall checks.
    if(!(steps&1023u)){++native_watchdog_samples;require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");}
    trace[steps%32].cpu=active;trace[steps%32].pc=g_cpu.R[15];trace[steps%32].thumb=(g_cpu.cpsr>>5)&1;
    if(profile->memory_trace){DevTraceInstruction* row=&memory_instructions[memory_instruction_count++%128];
        row->step=steps+1;row->cpu=active;row->status=g_cpu.cpsr;memcpy(row->regs,g_cpu.R,sizeof(row->regs));
        row->control=cp15.control;row->region[0]=cp15.region[0];row->region[1]=cp15.region[1];row->wram=wram_control;
        if(watch_window_active && watch_instruction_count<1088)watch_instructions[watch_instruction_count++]=*row;
    }
    ++steps;if(g_cpu.cpsr&32)++thumb_steps;g_nds_unwinding=1;
    if(rb_lean && steps>=ivalice_tight_step_end)tight_publish(active); /* the bound was reached: move it */
}
/* The coarse timing helpers are defined through dev_region_lean.h, whose copies --tight2
 * region code calls directly (same value by construction). */
uint32_t arm9_refill_cycles(uint32_t pc){return ivalice_dev_refill_cycles(pc);}
uint32_t arm7_refill_cycles(uint32_t pc){return ivalice_dev_refill_cycles(pc);}
uint32_t runtime_mem_cycles_slow(uint32_t a,uint32_t n,uint32_t seq){return ivalice_dev_mem_cycles(a,n,seq);}
uint32_t runtime_code_cycles(uint32_t pc){(void)pc;return 1;}
uint32_t runtime_clz(uint32_t value){
    require(active==0,"ARM7 CLZ undefined-instruction exception unavailable");
    unsigned count=0;for(uint32_t bit=0x80000000u;bit && !(value&bit);bit>>=1)++count;return count;
}
uint32_t runtime_mul_cycles(uint32_t operand,uint32_t signed_variant,uint32_t extra){
    if(active==0)return 1;
    if(g_cpu.cpsr&32u){g_cpu.cpsr&=~0x20000000u;signed_variant=extra=0;}
    /* ARM7 signed early termination; Thumb's unpredictable C is chosen clear
     * to match the generated ABI profile. Overall bus timing remains coarse. */
    if(signed_variant && (operand&0x80000000u))operand=~operand;
    unsigned count=1;while(operand>255u){operand>>=8;++count;}
    return count+extra;
}
uint32_t arm7_cycle_combine(uint32_t f,uint32_t d,uint32_t l,uint32_t i){return ivalice_dev_arm7_combine(f,d,l,i);}
/* Flag updaters: the header functions region shards built with --flags inline (dev_region_lean.h). */
void arm_set_nz(uint32_t r){ivalice_dev_set_nz(r);}
void arm_set_nzc_logic(uint32_t r,uint32_t carry){ivalice_dev_set_nzc_logic(r,carry);}
void arm_set_nzcv_add(uint32_t a,uint32_t b,uint32_t r){ivalice_dev_set_nzcv_add(a,b,r);}
void arm_set_nzcv_sub(uint32_t a,uint32_t b,uint32_t r){ivalice_dev_set_nzcv_sub(a,b,r);}
void arm_set_nzcv_adc(uint32_t a,uint32_t b,uint32_t c,uint32_t r){ivalice_dev_set_nzcv_adc(a,b,c,r);}
void arm_set_nzcv_sbc(uint32_t a,uint32_t b,uint32_t c,uint32_t r){ivalice_dev_set_nzcv_sbc(a,b,c,r);}
uint32_t runtime_mrs_cpsr(void){return g_cpu.cpsr;}
uint32_t runtime_mrs_spsr(void){uint32_t value=0;require(dev_cpu_spsr(&g_cpu,&value),"SPSR unavailable in User/SYS mode");return value;}
void runtime_msr_cpsr(uint32_t value,uint32_t fields){ivalice_region_lean_v1.ok=0;require(dev_cpu_msr(&g_cpu,value,fields,0),"invalid CPU mode/status request");}
void runtime_msr_spsr(uint32_t value,uint32_t fields){require(dev_cpu_msr(&g_cpu,value,fields,1),"invalid SPSR request");}
uint32_t runtime_read_user_reg(uint32_t reg){require(reg<16,"invalid user register");return dev_cpu_user_read(&g_cpu,reg);}
void runtime_write_user_reg(uint32_t reg,uint32_t value){require(reg<16,"invalid user register");dev_cpu_user_write(&g_cpu,reg,value);}
void runtime_dispatch_with_exchange(uint32_t pc){g_cpu.cpsr=(g_cpu.cpsr&~32u)|((pc&1u)<<5);g_cpu.R[15]=pc&~1u;}
void runtime_dispatch(uint32_t pc){g_cpu.R[15]=pc&((g_cpu.cpsr&32u)?~1u:~3u);}
static void coproc_result(DevCp15Result result,uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2){
    if(result==DEV_CP15_OK)return;
    if(result==DEV_CP15_WFI){halt_cpu();return;}
    fprintf(stderr,"  coprocessor p%u op1=%u c%u c%u op2=%u\n",cp,op1,crn,crm,op2);
    dev_fail(result==DEV_CP15_WFI?"CP15 wait-for-interrupt scheduling unavailable":
             result==DEV_CP15_CONTROL?"unsupported CP15 control state":
             result==DEV_CP15_REGION?"invalid CP15 TCM region":"unsupported coprocessor tuple");
}
uint32_t runtime_coproc_read(uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2){
    require((g_cpu.cpsr&31u)!=16u,"User coprocessor undefined-instruction exception unavailable");
    uint32_t value=0;coproc_result(dev_cp15_read(&cp15,active,cp,op1,crn,crm,op2,&value),cp,op1,crn,crm,op2);return value;
}
void runtime_coproc_write(uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2,uint32_t value){
    ivalice_region_lean_v1.ok=0;
    require((g_cpu.cpsr&31u)!=16u,"User coprocessor undefined-instruction exception unavailable");
    const uint32_t control=cp15.control,itcm=cp15.region[1],dtcm=cp15.region[0];
    coproc_result(dev_cp15_write(&cp15,active,cp,op1,crn,crm,op2,value),cp,op1,crn,crm,op2);
    /* Region blocks, the bus fast path and write generations: the mapping depends only on
     * these three (dev_cp15_resolve). Write generations used to start a new epoch at every
     * CP15 write (cache maintenance, wait-for-interrupt: millions per run), which emptied
     * the selection cache although no answer could change (slow-frames, 2026-11-26). */
    if(control!=cp15.control || itcm!=cp15.region[1] || dtcm!=cp15.region[0]){++rb_map_epoch;rb_exit=1;bus_fast_flush();++gen_epoch;}
}
void runtime_coproc_cdp(uint32_t cp,uint32_t op1,uint32_t crn,uint32_t crm,uint32_t op2){
    require((g_cpu.cpsr&31u)!=16u,"User coprocessor undefined-instruction exception unavailable");
    coproc_result(DEV_CP15_UNKNOWN,cp,op1,crn,crm,op2);
}
void runtime_restore_cpsr_from_spsr(void){ivalice_region_lean_v1.ok=0;require(dev_cpu_restore(&g_cpu),"invalid SPSR exception return");}
void runtime_exception_return(uint32_t pc){runtime_restore_cpsr_from_spsr();runtime_dispatch(pc);}
void runtime_link_branch(NdsLinkSlot* slot){runtime_dispatch_with_exchange(slot->target_pc);}
void runtime_link_call(NdsLinkSlot* slot){runtime_dispatch_with_exchange(slot->target_pc);}
void runtime_link_fallthrough(NdsLinkSlot* slot){runtime_dispatch_with_exchange(slot->target_pc);}
void runtime_call_push_return(uint32_t pc){(void)pc;++calls;}
void runtime_call_cancel_return(uint32_t pc){(void)pc;}
int runtime_call_should_return(uint32_t pc){(void)pc;return 1;}
void runtime_tick_slow(uint32_t amount){(void)amount;dev_fail("cycle limit");}
bool runtime_should_yield_slow(void){dev_fail("unexpected yield");}
bool runtime_slice_yield(void){dev_fail("unexpected slice");}
void runtime_swi(uint32_t service){
    ivalice_region_lean_v1.ok=0;
    /* ARM SWI encodes the BIOS index in bits16..23; Thumb uses bits0..7. */
    if(!(g_cpu.cpsr&32u))service=(service>>16)&255u;
    if(service==6){halt_cpu();if(!active)g_cpu.R[0]=0;return;}
    if(active && service==0x1f){require((g_cpu.R[2]&0xc0u)==0x80,"ARM7 sleep/GBA mode unavailable");halt_cpu();return;}
    if(active && service==0x1c){
        uint32_t value=0;
        require(dev_bios_sound_volume(g_cpu.R[0],&value),"sound volume table index outside defined range");
        require(g_runtime_cycles<=UINT64_MAX-8u,"CPU cycle clock overflow");
        g_cpu.R[0]=value;g_runtime_cycles+=8u; /* coarse functional service cost, not measured BIOS timing */
        return;
    }
    if(active && service==0x1b){
        uint32_t value=0;
        require(dev_bios_sound_pitch(g_cpu.R[0],&value),"sound pitch table index outside defined range");
        require(g_runtime_cycles<=UINT64_MAX-8u,"CPU cycle clock overflow");
        g_cpu.R[0]=value;g_runtime_cycles+=8u; /* same disclosed coarse lookup cost */
        return;
    }
    /* Original CpuSet compatibility service. No BIOS instructions are used.
     * The public API specifies no return value; preserve caller registers.
     * Ordered CPU bus accesses intentionally retain overlap and TCM behavior. */
    if(service==0x0b){
        uint32_t source=g_cpu.R[0],destination=g_cpu.R[1],mode=g_cpu.R[2],count=mode&0x1fffffu;
        if(!count)return;
        unsigned width=(mode&0x04000000u)?4u:2u,fill=(mode>>24)&1u;
        require(!((source|destination)&(width-1)),"CpuSet requires aligned addresses");
        require((uint64_t)source+(fill?width:(uint64_t)count*width)<=0x100000000ull &&
                (uint64_t)destination+(uint64_t)count*width<=0x100000000ull,"CpuSet address wrap");
        uint64_t cost=(uint64_t)count*(active?2u:4u);
        require(cost<=UINT64_MAX-g_runtime_cycles,"CPU cycle clock overflow");
        uint32_t value=fill?read_bus(source,width):0;
        for(uint32_t i=0;i<count;++i){
            if(!(i&255u))require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");
            if(!fill)value=read_bus(source+i*width,width);
            write_bus(destination+i*width,value,width);
        }
        g_runtime_cycles+=cost;return;
    }
    /* Original GetCRC16 interface: ordered halfword CPU-bus reads, reflected
     * polynomial A001, and documented last-halfword return in R3. Other
     * caller registers/status are preserved; this is not BIOS instruction code. */
    if(service==0x0e){
        uint32_t source=g_cpu.R[1],size=g_cpu.R[2],crc=g_cpu.R[0]&0xffffu,last=g_cpu.R[3];
        require(!((source|size)&1u),"GetCRC16 requires even address and size");
        require((uint64_t)source+size<=0x100000000ull,"GetCRC16 address wrap");
        uint64_t cost=(uint64_t)size*(active?8u:16u);
        require(cost<=UINT64_MAX-g_runtime_cycles,"CPU cycle clock overflow");
        for(uint32_t off=0;off<size;off+=2){
            if(!(off&255u))require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");
            last=read_bus(source+off,2);
            for(unsigned byte=0;byte<2;++byte){crc^=(last>>(8*byte))&0xffu;
                for(unsigned bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1u)?0xa001u:0u);}
        }
        g_cpu.R[0]=crc;g_cpu.R[3]=last;g_runtime_cycles+=cost;return;
    }
    /* The emitter has already advanced R15. BIOS-free NDS Thumb service3:
     * SUB/BGT delay, preserving caller status/registers except R0. No BIOS code
     * or exception-vector execution. Timing is the declared coarse loop model. */
    if((g_cpu.cpsr&32u) && service==3){
        uint32_t count=g_cpu.R[0];require(count<0x80000000u,"WaitByLoop invalid delay");
        unsigned per_loop=active || (cp15.control&0x1000u)?4u:16u;
        uint64_t delay=(uint64_t)per_loop*(count?count:1u);require(delay<=UINT64_MAX-g_runtime_cycles,"CPU cycle clock overflow");
        g_cpu.R[0]=count?0u:0xffffffffu;g_runtime_cycles+=delay;return;
    }
    fprintf(stderr,"  BIOS service=%08x cpu=%u thumb=%u\n",service,active,(g_cpu.cpsr>>5)&1u);
    dev_fail("BIOS/SWI unsupported");
}
void runtime_dispatch_bad_entry(uint32_t pc){(void)pc;dev_fail("bad native entry");}
void runtime_unimplemented_op(const char* op,uint32_t pc){(void)pc;dev_fail(op);}
void runtime_note_live_write(uint32_t a,uint32_t n,uint32_t old,uint32_t v){(void)a;(void)n;(void)old;(void)v;dev_fail("unchecked code write");}
void runtime_note_code_write_pages(const uint32_t* p,uint32_t n){(void)p;(void)n;dev_fail("unchecked code write");}
void runtime_live_transfer_slow(uint32_t a,uint32_t b,uint32_t k){(void)a;(void)b;(void)k;dev_fail("unexpected transfer hook");}
void runtime_trace_event_slow(uint32_t k,uint32_t pc,uint32_t a,uint32_t v,uint32_t n){(void)k;(void)pc;(void)a;(void)v;(void)n;dev_fail("unexpected trace hook");}
/* Match a bounded live instruction view to already supplied loader images.
 * Only address ranges leave this helper. Actual execution always validates bytes. */
static void observe_native_copy(unsigned cpu,uint32_t pc,unsigned thumb){
    uint8_t sample[256];size_t available=0;
    for(;available<sizeof(sample) && (uint64_t)pc+available<=0xffffffffull;++available){
        const uint8_t* b=view(cpu,pc+(uint32_t)available,DEV_FETCH);if(!b)break;sample[available]=*b;
    }
    const DevImageSegment* match=NULL;size_t offset=0,matched=0;
    for(size_t size=256;size>=8;size/=2){
        if(available<size)continue;
        unsigned found=0;
        for(size_t image=0;image<profile->image_count;++image){const DevImageSegment* source=&profile->images[image];
            if(profile->copy_source_image[cpu] && image+1!=profile->copy_source_image[cpu])continue;
            if(!(source->cpu_mask&(1u<<cpu)) || source->size<size)continue;
            for(size_t i=0;i<=source->size-size;++i)if(!((source->address+i)&(thumb?1u:3u)) && !memcmp(source->bytes+i,sample,size)){
                ++found;match=source;offset=i;if(found>1)break;
            }
            if(found>1)break;
        }
        if(found==1){matched=size;break;}match=NULL;
    }
    if(!match){
        unsigned zero=available!=0,ones=available!=0;
        for(size_t i=0;i<available;++i){if(sample[i])zero=0;if(sample[i]!=0xff)ones=0;}
        unsigned matches[2]={0,0};
        if(available>=4)for(size_t image=0;image<profile->image_count;++image){
            const DevImageSegment* source=&profile->images[image];
            if(source->size<4)continue;
            for(size_t i=0;i+4<=source->size;++i)if(!((source->address+i)&(thumb?1u:3u)) && !memcmp(source->bytes+i,sample,4))
                ++matches[(source->cpu_mask&(1u<<cpu))?0:1];
        }
        uint32_t hash4=2166136261u,hash8=2166136261u,hash_all=2166136261u;
        for(size_t i=0;i<available && i<8;++i){hash8=(hash8^sample[i])*16777619u;if(i<4)hash4=(hash4^sample[i])*16777619u;}
        for(size_t i=0;i<available;++i)hash_all=(hash_all^sample[i])*16777619u;
        fprintf(stderr,"  native copy prefix hashes=%08x,%08x,%08x\n",hash4,hash8,hash_all);
        fprintf(stderr,"  native copy mapping unresolved available=%zu zero=%u ff=%u visible_word_matches=%u hidden_word_matches=%u wram=%u\n",available,zero,ones,matches[0],matches[1],wram_control);return;
    }
    size_t forward=matched;
    while(offset+forward<match->size && forward<16384 && (uint64_t)pc+forward<0x100000000ull){
        const uint8_t* b=view(cpu,pc+(uint32_t)forward,DEV_FETCH);if(!b || *b!=match->bytes[offset+forward])break;++forward;}
    forward&=thumb?~(size_t)1:~(size_t)3;
    profile->missing_copy(cpu,pc,thumb,pc,match->address+(uint32_t)offset,forward);
}
static int run_dma(unsigned cpu){
    dev_dma_card_request(&dma,cpu,dev_card_ready(&card,cpu));
    dev_dma_geometry_request(&dma,dev_geometry_dma_ready());
    DevDmaUnit unit;if(!dev_dma_next(&dma,cpu,&unit))return 0;
    require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");
    uint64_t cost=cpu?2u:4u; /* one read and write, coarse system-bus timing */
    require(cost<=UINT64_MAX-cycles[cpu],"DMA cycle clock overflow");
    /* ARM9's low 32MiB has no DMA-visible target, nor has the ARM7's boot ROM. A transfer
     * with BOTH ends there has no memory effect. Do not invent a read value for other cases.
     * The game's library ends each DMA0 stop with such a transfer; on the ARM7 only the soft
     * reset does so. A development profile may still map RAM there. */
    if(!dev_dma_unit_inert(cpu,&unit) || (cpu && (locate(cpu,unit.source,unit.width,DEV_R) || locate(cpu,unit.destination,unit.width,DEV_W)))){
        dma_bus=1;uint32_t value=read_bus(unit.source,unit.width);write_bus(unit.destination,value,unit.width);dma_bus=0;
    }
    ipc.interrupt_flags[cpu]|=dev_dma_complete(&dma,cpu,unit.channel);cycles[cpu]+=cost;
    return 1;
}
static void irq_clock(unsigned cpu,unsigned system_ticks){
    uint64_t cost=(uint64_t)system_ticks*(cpu?1u:2u);
    require(cost<=UINT64_MAX-cycles[cpu],"IRQ cycle clock overflow");cycles[cpu]+=cost;
}
static void enter_irq(unsigned cpu){
    require(profile->native_irq,"IRQ exception delivery unsupported");
    require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");
    require(irq_operations<limit,"IRQ wrapper limit");++irq_operations;
    require(irq_depth[cpu]<8,"IRQ nesting limit");
    uint32_t interrupted=g_cpu.R[15],saved=g_cpu.cpsr;
    require(interrupted<=UINT32_MAX-4u,"IRQ return address wrap");
    uint32_t base=cp15.region[0]&0xfffff000u;
    require(cpu || base<=UINT32_MAX-0x3ffcu,"IRQ vector address wrap");
    uint32_t vector=cpu?0x0380fffcu:base+0x3ffcu;
    if(!cpu){size_t span=0;require(dev_cp15_resolve(&cp15,0,vector,DEV_DATA_READ,&span)!=NULL && span>=4,"IRQ requires ARM9 DTCM vector storage");}
    uint32_t handler=read_bus(vector,4);
    require(handler && (!(handler&1u)?!(handler&3u):1),"IRQ handler pointer invalid");
    require(!cpu || !(handler&1u),"ARM7 Thumb IRQ handler unsupported");
    require(dev_cpu_set_cpsr(&g_cpu,(saved&~0x3fu)|0x92u),"IRQ mode switch invalid");
    g_cpu.banked_spsr[ARM_BANK_IRQ]=saved;g_cpu.R[14]=interrupted+4u;
    uint32_t stack=g_cpu.R[13];require(stack>=24 && !(stack&3u),"IRQ stack invalid");stack-=24;
    for(unsigned r=0;r<4;++r)write_bus(stack+4*r,g_cpu.R[r],4);
    write_bus(stack+16,g_cpu.R[12],4);write_bus(stack+20,g_cpu.R[14],4);
    g_cpu.R[13]=stack;g_cpu.R[0]=0x04000000;g_cpu.R[14]=DEV_IRQ_RETURN;
    runtime_dispatch_with_exchange(handler);
    ++irq_depth[cpu];++irq_entries[cpu];irq_clock(cpu,14);contexts[cpu]=g_cpu;
}
static void return_irq(unsigned cpu){
    require(profile->native_irq && irq_depth[cpu] && (g_cpu.cpsr&31u)==18u,"IRQ return without active wrapper");
    require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");
    require(irq_operations<limit,"IRQ wrapper limit");++irq_operations;
    uint32_t stack=g_cpu.R[13],values[6];require(!(stack&3u) && stack<=UINT32_MAX-24u,"IRQ stack invalid");
    for(unsigned r=0;r<6;++r)values[r]=read_bus(stack+4*r,4);
    for(unsigned r=0;r<4;++r)g_cpu.R[r]=values[r];
    g_cpu.R[12]=values[4];g_cpu.R[14]=values[5];g_cpu.R[13]=stack+24;
    require(values[5]>=4,"IRQ return address invalid");
    runtime_exception_return(values[5]-4u);
    --irq_depth[cpu];++irq_returns[cpu];irq_clock(cpu,12);contexts[cpu]=g_cpu;
}
/* Constant split arguments keep section checks out of ordinary scheduler turns. */
#if defined(_MSC_VER)
static __forceinline
#elif defined(__GNUC__) || defined(__clang__)
static inline __attribute__((always_inline))
#else
static inline
#endif
void advance_devices(unsigned cpu,unsigned split){
    /* Before the deadline the eager call would raise no IRQ; see timer_sync. */
    timer_now[cpu]=cpu?cycles[1]:cycles[0]/2;
    if(timer_now[cpu]<timers.last[cpu] || timer_now[cpu]>=timer_deadline[cpu]){
        uint32_t timer_irq=0;require(dev_timer_advance(&timers,cpu,timer_now[cpu],&timer_irq),"timer clock moved backwards");
        ipc.interrupt_flags[cpu]|=timer_irq;timer_deadline_update(cpu);
    }
    if(split)dev_perf_cpu_device_next(DEV_DEVICE_MATH_SPI);
    if(!cpu)require(dev_math_advance(&maths,cycles[0]/2),"math clock moved backwards");
    if(cpu){uint32_t spi_irq=0;check_spi(dev_spi_advance(&spi,cycles[1],&spi_irq));ipc.interrupt_flags[1]|=spi_irq;}
    if(profile->cycle_scheduler){
        if(split)dev_perf_cpu_device_next(DEV_DEVICE_RASTER_RTC_WIFI);
        uint64_t ticks=cpu?cycles[1]:cycles[0]/2;uint32_t raster_irq[2]={0,0};
        if(ticks>=raster.time)require(dev_raster_advance(&raster,ticks,raster_irq),"raster clock moved backwards");
        uint32_t rtc_irq=0;if(ticks>=rtc.time)check_rtc(dev_rtc_advance(&rtc,ticks,input.rcnt,&rtc_irq));
        ipc.interrupt_flags[1]|=rtc_irq;
        if(wifi.powered || wifi.irq_pending){wifi_sync();if(ticks>=wifi.time)check_wifi(dev_wifi_advance(&wifi,ticks));}
        if(ticks>wifi_seen)wifi_seen=ticks;
        ipc.interrupt_flags[0]|=raster_irq[0];ipc.interrupt_flags[1]|=raster_irq[1];
        if(split)dev_perf_cpu_device_next(DEV_DEVICE_VIDEO_AUDIO);
        dev_video_time(ticks);audio_time(ticks);
    }
    if(split)dev_perf_cpu_device_next(DEV_DEVICE_CARD);
    uint64_t card_ticks=cpu?cycles[1]:cycles[0]/2;
    if(!card_idle()){card_sync();if(card_ticks>=card.time)check_card(dev_card_advance(&card,card_ticks));}
    if(card_ticks>card_seen)card_seen=card_ticks;
    for(unsigned c=0;c<2;++c)ipc.interrupt_flags[c]|=dev_card_irq(&card,c);
    if(split)dev_perf_cpu_device_next(DEV_DEVICE_GEOMETRY_IRQ);
    if(dev_geometry_enabled())ipc.interrupt_flags[0]=(ipc.interrupt_flags[0]&~(1u<<21))|dev_geometry_irq();
}
/* Opt-in native table search and touch-panel wait (IVALICE_DEV_NATIVE_SEARCH,
 * IVALICE_DEV_NATIVE_TPWAIT); docs/DEV_LOG_NATIVE_SEARCH_TP_20261123.md. */
#include "dev_native_search_tp.inc"
/* Native-mode NitroSDK MI copy/fill routines (docs/DEV_LOG_NATIVE_MATH_MI_20261123.md).
 * IVALICE_DEV_NATIVE_MI=1: at a recognised ARM9 routine entry whose code words
 * match, the whole call runs in one scheduler turn. Every guest load and store
 * still goes through read_bus/write_bus in the loop's own order and width, the
 * exit registers and flags are exact, execution returns to LR, and ARM9 is
 * charged the plan's declared cost. Changed timing: no guest instructions are
 * retired for the call, all its accesses happen at one instant, and no IRQ or
 * DMA unit can run in the middle of it. Only plain memory, palette/VRAM/OAM and
 * (as a destination) the 3D toon table are accepted; anything else runs the
 * guest loop.
 * =shadow changes nothing: it predicts each call at entry from current memory
 * and compares memory, registers and flags when the guest loop returns.
 * IVALICE_DEV_NATIVE_MATH=1 makes math-unit results ready at once (dev_math.h). */
enum {NM_CODE=DEV_NATIVE_MI_CHECKS,NM_DMA,NM_REGION,NM_NESTED,NM_REASONS};
static unsigned native_mi_mode,native_math; /* MI: 0 off, 1 shadow, 2 native */
/* Widescreen prototype, step 2 (IVALICE_DEV_WIDE_TERRAIN=1, needs IVALICE_DEV_WIDE;
 * docs/WIDESCREEN_FEASIBILITY_01.md). The battle map renderer draws a map quad only
 * when its screen box overlaps the 256x192 view: the guest routine 0x0208B0BC
 * tests a box the two quad passes copy to their stack just before the call
 * (callers 0x0208CCC4 and 0x0208CFC0; nothing else reads that copy). At the
 * routine's entry from those two callers, the copy's left edge is moved left and
 * its right edge right by the extra side width, then the guest's own code runs:
 * quads up to that many pixels beyond either edge are sent to the 3D engine as
 * well. This CHANGES what the game computes (more geometry, more instructions);
 * check it against the reference mode. Vertical culling and every other caller
 * are unchanged. The routine's two bound constants are checked first. */
#define WIDE_TERRAIN_TEST 0x0208B0BCu
static unsigned wide_terrain,wide_terrain_extra;
static unsigned long long wide_terrain_calls,wide_terrain_other,wide_terrain_refused,wide_terrain_repeat;
static uint32_t wide_terrain_sp;static uint16_t wide_terrain_written[2];
static void wide_terrain_report(void){
    fprintf(stderr,"DEV_WIDE_TERRAIN extra=%u widened=%llu other_callers=%llu refused=%llu repeated=%llu\n",wide_terrain_extra,
        wide_terrain_calls,wide_terrain_other,wide_terrain_refused,wide_terrain_repeat);
}
static void wide_terrain_init(void){
    const char* text=getenv("IVALICE_DEV_WIDE_TERRAIN");
    wide_terrain=text && !strcmp(text,"1");
    require(!text || !*text || wide_terrain,"IVALICE_DEV_WIDE_TERRAIN must be 1");
    wide_terrain_calls=wide_terrain_other=wide_terrain_refused=wide_terrain_repeat=0;wide_terrain_sp=0;
    if(!wide_terrain)return;
    require(dev_geometry_enabled() && dev_geometry_width()>256u,"IVALICE_DEV_WIDE_TERRAIN needs IVALICE_DEV_WIDE");
    wide_terrain_extra=(dev_geometry_width()-256u)/2u;
    fprintf(stderr,"DEV_WIDE_TERRAIN requested extra=%u\n",wide_terrain_extra);
    static int reported;if(!reported){reported=1;atexit(wide_terrain_report);}
}
static void wide_terrain_hit(void){
    const uint32_t lr=g_cpu.R[14],box=g_cpu.R[1],sp=g_cpu.R[13];
    if(lr!=0x0208CCC8u && lr!=0x0208CFC4u){++wide_terrain_other;return;}
    /* add r0,r12,#0x100 (x + 256) and add r0,r3,#0xc0 (y + 192) */
    if(read_bus(0x0208B0FCu,4)!=0xE28C0C01u || read_bus(0x0208B110u,4)!=0xE28300C0u){++wide_terrain_refused;return;}
    const uint16_t left=(uint16_t)read_bus(box,2),right=(uint16_t)read_bus(box+4u,2);
    /* The same call seen again (an interrupt taken at the entry, then resumed): not widened twice. */
    if(sp==wide_terrain_sp && left==wide_terrain_written[0] && right==wide_terrain_written[1]){++wide_terrain_repeat;return;}
    const int32_t l=(int16_t)left-(int32_t)wide_terrain_extra,r=(int16_t)right+(int32_t)wide_terrain_extra;
    wide_terrain_written[0]=(uint16_t)(l<-32768?-32768:l);wide_terrain_written[1]=(uint16_t)(r>32767?32767:r);
    write_bus(box,wide_terrain_written[0],2);write_bus(box+4u,wide_terrain_written[1],2);
    wide_terrain_sp=sp;++wide_terrain_calls;
}
static unsigned native_gxwait,native_spi;    /* gxwait: 0 off, 1 census, 2 exact; spi: 0 off, 1 byte at once, 2 exact */
static unsigned native_rampoll;              /* RAM flag poll 0x0200DFF4: 0 off, 1 census, 2 exact */
static unsigned native_wait_jump;            /* IVALICE_DEV_NATIVE_WAIT_JUMP: 0 off, 1 census, 2 held reads inside slices */
#define NATIVE_POLL_ANY (native_gxwait || native_spi==2 || native_rampoll)
/* Native geometry busy wait: exact poll-loop stepping (docs/DEV_LOG_NATIVE_GX_SPI_20261123.md). */
#include "dev_native_gx.inc"
#include "dev_spin_wait_hook.inc"
static unsigned long long memory_calls[DEV_NATIVE_MI_ROUTINES], memory_completed[DEV_NATIVE_MI_ROUTINES],
    memory_bytes_written, memory_cycles, memory_guest_instructions, memory_fallbacks[NM_REASONS], memory_matches,
    memory_mismatches, memory_interruptions, memory_checks_abandoned;
static struct {unsigned pending,routine,thumb,mode,depth;uint32_t r[16],cpsr,sp;unsigned long long irq;DevNativeMiShadow overlay;} nm_shadow;
static int native_mi_code(const DevNativeMiRoutine* routine){
    /* Usually one contiguous fetch view (as view() resolves it); else byte by byte. */
    const uint32_t bytes=4u*routine->words;size_t span=0;
    const uint8_t* p=dev_cp15_resolve(&cp15,0,routine->entry,DEV_FETCH,&span);
    if(!p){p=locate(0,routine->entry,bytes,DEV_R|DEV_X);span=p?bytes:0;}
    for(unsigned i=0;i<routine->words;++i){uint32_t word=0;
        for(unsigned j=0;j<4;++j){
            const uint8_t* b=p && span>=bytes?p+4u*i+j:view(0,routine->entry+4u*i+j,DEV_FETCH);
            if(!b)return 0;
            word|=(uint32_t)*b<<(8*j);
        }
        if(word!=routine->code[i])return 0;
    }
    return 1;
}
/* Plain memory (checked once per 4 KiB page, the granularity of every RAM, TCM
 * and mirror window) or video memory, which read_bus/write_bus route to the
 * video model exactly as guest accesses are. No other device is accepted. */
static int native_mi_region(uint32_t a,uint32_t n,DevAccess access,uint32_t* refused){
    for(uint64_t p=a,end=(uint64_t)a+n;p<end;p=(p|0xfffu)+1u){
        if(p>=0x05000000u && end<=0x08000000u)continue;
        /* 3D toon table, written only (the game copies 64 bytes there each frame).
         * write_bus routes each store to dev_geometry_write -> GPU3D ToonTable[i]=v:
         * a plain latch read at the next frame start, with no FIFO, stall or IRQ. */
        if(access==DEV_DATA_WRITE && p>=0x04000380u && end<=0x040003c0u && dev_geometry_enabled())continue;
        if(!view(0,(uint32_t)p,access)){*refused=(uint32_t)p;return 0;}
    }
    return 1;
}
/* Refused-range census: calls refused for their region, by the high byte
 * (address bits 24-27) of the refused address and the side that failed
 * (0 source, 1 destination, 2 stack); the first few are listed in full. */
static unsigned long long memory_refused_regions[3][16];
static unsigned memory_refusals_logged;
static void native_mi_refused(int routine,const DevNativeMiPlan* plan,unsigned side,uint32_t at){
    ++memory_fallbacks[NM_REGION];
    ++memory_refused_regions[side][(at >> 24) & 15u];
    if (memory_refusals_logged < 16) {
        ++memory_refusals_logged;
        fprintf(stderr,"DEV_NATIVE_MI_REFUSED routine=%s side=%s at=%08x src=%08x dst=%08x bytes=%u lr=%08x\n",dev_native_mi_routines[routine].name,
            side==0?"source":side==1?"destination":"stack",at,plan->source,plan->destination,plan->destination_bytes,g_cpu.R[14]);
    }
}
static int native_mi_check(int routine,DevNativeMiPlan* plan){
    if (!native_mi_code(&dev_native_mi_routines[routine])) {
        ++memory_fallbacks[NM_CODE];
        return 0;
    }
    DevNativeMiCheck check=dev_native_mi_plan((unsigned)routine,g_cpu.R,plan);
    if (check != DEV_NATIVE_MI_OK) {
        ++memory_fallbacks[check];
        return 0;
    }
    if (dma.running_channels) {
        ++memory_fallbacks[NM_DMA];
        return 0;
    }
    uint32_t at=0;
    if(!native_mi_region(plan->source,plan->source_bytes,DEV_DATA_READ,&at)){native_mi_refused(routine,plan,0,at);return 0;}
    if(!native_mi_region(plan->destination,plan->destination_bytes,DEV_DATA_WRITE,&at)){native_mi_refused(routine,plan,1,at);return 0;}
    if(!native_mi_region(plan->stack,plan->stack_bytes,DEV_DATA_WRITE,&at)){native_mi_refused(routine,plan,2,at);return 0;}
    return 1;
}
static uint32_t native_mi_read(void* context,uint32_t a,unsigned n){(void)context;return read_bus(a,n);}
static void native_mi_write(void* context,uint32_t a,uint32_t v,unsigned n){(void)context;write_bus(a,v,n);}
static int native_mi_peek(void* context,uint32_t a,uint8_t* v){
    (void)context;const uint8_t* b=view(0,a,DEV_DATA_READ);
    if(b){*v=*b;return 1;}
    if(a>=0x05000000u && a<0x08000000u){*v=(uint8_t)dev_video_read(0,a,1);return 1;}
    return dev_geometry_peek_toon(a,v);
}
static void native_mi_count(int routine,const DevNativeMiPlan* plan){
    ++memory_completed[routine];
    memory_bytes_written += plan->destination_bytes;
    memory_cycles += plan->cost;
    memory_guest_instructions += plan->guest_instructions;
}
static void native_mi_compare(void){
    const char* bad=NULL;uint32_t where=0;
    if(nm_shadow.overlay.failed)bad="peek";
    else if(!dev_native_mi_shadow_compare(&nm_shadow.overlay,&where))bad="memory";
    for(unsigned i=0;i<16 && !bad;++i)if(g_cpu.R[i]!=nm_shadow.r[i]){bad="registers";where=i;}
    if(!bad && (g_cpu.cpsr>>28)!=(nm_shadow.cpsr>>28))bad="flags";
    const unsigned interrupted = irq_entries[0] != nm_shadow.irq;
    memory_interruptions += interrupted;
    if (!bad)
        ++memory_matches;
    else if (++memory_mismatches <= 8)
        fprintf(stderr, "DEV_NATIVE_MI_MISMATCH call=%llu routine=%s field=%s at=%08x interrupted=%u\n",
                memory_matches + memory_mismatches, dev_native_mi_routines[nm_shadow.routine].name, bad, where,
                interrupted);
    dev_native_mi_shadow_end(&nm_shadow.overlay);nm_shadow.pending=0;
}
/* One ARM9 turn at pc; returns 1 when a native call replaced the turn. */
static int native_mi_turn(uint32_t pc,unsigned thumb){
    if(nm_shadow.pending && pc==nm_shadow.r[15] && thumb==nm_shadow.thumb && g_cpu.R[13]==nm_shadow.sp &&
       (g_cpu.cpsr&0x1fu)==nm_shadow.mode)native_mi_compare();
    if(thumb || pc-0x020093B8u>0x020094B4u-0x020093B8u)return 0;
    const int routine=dev_native_mi_routine(pc);
    if(routine<0)return 0;
    ++memory_calls[routine];
    DevNativeMiPlan plan;
    if(native_mi_mode==2){
        if(!native_mi_check(routine,&plan))return 0;
        const DevNativeMiBus bus={NULL,native_mi_read,native_mi_write};
        dev_native_mi_run(&plan,g_cpu.R,&g_cpu.cpsr,&bus);
        require(plan.cost<=UINT64_MAX-cycles[0],"CPU cycle clock overflow");
        cycles[0]+=plan.cost;contexts[0]=g_cpu;native_mi_count(routine,&plan);return 1;
    }
    if(nm_shadow.pending){
        /* A call from an interrupt handler inside a watched call is not predicted. */
        if (irq_depth[0] > nm_shadow.depth) {
            ++memory_fallbacks[NM_NESTED];
            return 0;
        }
        ++memory_checks_abandoned;
        dev_native_mi_shadow_end(&nm_shadow.overlay);
        nm_shadow.pending = 0;
    }
    if(!native_mi_check(routine,&plan))return 0;
    require(dev_native_mi_shadow_begin(&nm_shadow.overlay,&plan,NULL,native_mi_peek),"native MI shadow memory unavailable");
    memcpy(nm_shadow.r,g_cpu.R,sizeof(nm_shadow.r));nm_shadow.cpsr=g_cpu.cpsr;
    DevNativeMiBus overlay=dev_native_mi_shadow_bus(&nm_shadow.overlay);
    dev_native_mi_run(&plan,nm_shadow.r,&nm_shadow.cpsr,&overlay);
    nm_shadow.routine=(unsigned)routine;nm_shadow.thumb=(nm_shadow.cpsr>>5)&1u;nm_shadow.sp=g_cpu.R[13];
    nm_shadow.mode=g_cpu.cpsr&0x1fu;nm_shadow.depth=irq_depth[0];nm_shadow.irq=irq_entries[0];nm_shadow.pending=1;
    native_mi_count(routine,&plan);return 0;
}
static void native_mi_report(void){
    if(native_math)fprintf(stderr,"DEV_NATIVE_MATH mode=native divisions=%llu roots=%llu\n",
        (unsigned long long)maths.divisions,(unsigned long long)maths.roots);
    if(native_spi)fprintf(stderr,"DEV_NATIVE_SPI mode=%s bytes=%llu\n",native_spi==2?"exact":"byte",(unsigned long long)card.serial_bytes);
    native_poll_report();
    if(!native_mi_mode)return;
    fprintf(
        stderr,
        "DEV_NATIVE_MI mode=%s calls=%llu,%llu,%llu,%llu,%llu,%llu done=%llu,%llu,%llu,%llu,%llu,%llu bytes=%llu "
        "charged_cycles=%llu guest_instructions=%llu fallbacks=size:%llu,align:%llu,address:%llu,code:%llu,dma:%llu,region:%llu,nested:%llu "
        "shadow_match=%llu shadow_mismatch=%llu shadow_interrupted=%llu shadow_abandoned=%llu shadow_pending=%u\n",
        native_mi_mode == 2 ? "native" : "shadow", memory_calls[0], memory_calls[1], memory_calls[2],
        memory_calls[3], memory_calls[4], memory_calls[5], memory_completed[0], memory_completed[1],
        memory_completed[2], memory_completed[3], memory_completed[4], memory_completed[5], memory_bytes_written,
        memory_cycles, memory_guest_instructions, memory_fallbacks[DEV_NATIVE_MI_SIZE],
        memory_fallbacks[DEV_NATIVE_MI_ALIGN], memory_fallbacks[DEV_NATIVE_MI_ADDRESS], memory_fallbacks[NM_CODE],
        memory_fallbacks[NM_DMA], memory_fallbacks[NM_REGION], memory_fallbacks[NM_NESTED], memory_matches,
        memory_mismatches, memory_interruptions, memory_checks_abandoned, nm_shadow.pending);
    if (memory_fallbacks[NM_REGION]) {
        fprintf(stderr,"DEV_NATIVE_MI_REFUSED_REGIONS");
        for (unsigned side = 0; side < 3; ++side)
            for (unsigned hi = 0; hi < 16; ++hi)
                if (memory_refused_regions[side][hi])
                    fprintf(stderr, " %s:0x%02x=%llu",
                            side == 0   ? "source"
                            : side == 1 ? "destination"
                                        : "stack",
                            hi, memory_refused_regions[side][hi]);
        fprintf(stderr,"\n");
    }
}
#include "dev_native_adpcm_hook.inc"
#include "dev_native_scan_hook.inc"
/* Exact block execution (opt-in IVALICE_DEV_BLOCKS=1, milestone 1 of
 * docs/DECISIONS_WHOLE_FUNCTION_BANKS_01.md). A block function contains, per
 * instruction, exactly the C statements of the per-instruction function it was
 * verified against (tools/prepare_block_bank.py). It is called only when the
 * ordinary selector picked that verified function. After each retired
 * instruction whose next step stays inside the block, the generated code asks
 * ivalice_block_continue(). That commits the instruction exactly as
 * run_one_body does, then makes every decision of the ordinary loop and the
 * next turn: same frame, same CPU chosen, the same device advance, no stall,
 * DMA, halt, IRQ return, stop or IRQ, and the ordinary selection of the next
 * instruction must yield its verified per-instruction row. Only then does it
 * continue in place. A device advance made here and not followed by an
 * instruction is repeated by the ordinary turn at the same clock (idempotent). */
static unsigned blocks_enabled,block_active,block_cpu,block_stopped;
static uint64_t block_frame;
static void (*block_fn)(void);
static unsigned long long block_calls,block_continued,block_stops[8];
static const NdsDispatchEntry* block_row(unsigned cpu,uint32_t pc,unsigned thumb,unsigned* index){
    const DevBlockBank* b=&profile->blocks[cpu];unsigned lower=0,upper=b->count;
    while(lower<upper){unsigned mid=lower+(upper-lower)/2;const NdsDispatchEntry* e=&b->rows[mid];
        if(e->addr<pc || (e->addr==pc && e->thumb<thumb))lower=mid+1;else upper=mid;}
    if(lower<b->count && b->rows[lower].addr==pc && b->rows[lower].thumb==thumb){*index=lower;return &b->rows[lower];}
    return NULL;
}
static int block_stop(unsigned reason){++block_stops[reason];return 0;}
/* Milestone 2 step 1. When the bank holds exactly one row for a block row's
 * (address, mode) and that row is the verified function, both selectors visit
 * only that row: MATCH exactly when its own code bytes and dependencies are
 * live. Checking that row directly gives the same answer without the lookup. */
static const NdsDispatchEntry** block_only[2];
static unsigned long long block_direct;
static void block_prepare(const DevBootProfile* p){
    for(unsigned cpu=0;cpu<2;++cpu){
        free((void*)block_only[cpu]);block_only[cpu]=NULL;
        const DevBlockBank* b=&p->blocks[cpu];const DevNativeBank* bank=&p->banks[cpu];
        if(!b->count)continue;
        block_only[cpu]=(const NdsDispatchEntry**)calloc(b->count,sizeof(*block_only[cpu]));
        require(block_only[cpu]!=NULL,"block table allocation");
        for(unsigned i=0;i<b->count;++i){
            const uint32_t pc=b->rows[i].addr;const unsigned thumb=b->rows[i].thumb;
            unsigned lower=0,upper=bank->count;
            while(lower<upper){unsigned mid=lower+(upper-lower)/2;const NdsDispatchEntry* e=&bank->entries[mid];
                if(e->addr<pc || (e->addr==pc && e->thumb<thumb))lower=mid+1;else upper=mid;}
            if(lower<bank->count && bank->entries[lower].addr==pc && bank->entries[lower].thumb==thumb &&
               !(lower+1<bank->count && bank->entries[lower+1].addr==pc && bank->entries[lower+1].thumb==thumb) &&
               bank->entries[lower].fn==b->verified[i])
                block_only[cpu][i]=&bank->entries[lower];
        }
    }
}
/* The single-row case of dev_native_validate.inc, returning MATCH or not. */
static int block_row_live(unsigned cpu,uint32_t pc,unsigned thumb,const NdsDispatchEntry* e){
    const NdsStaticValidation* v=e->validation;
    if(!e->fn || !v || !v->expected || v->addr>pc || v->size<(thumb?2u:4u) ||
       (uint64_t)pc+(thumb?2u:4u)>(uint64_t)v->addr+v->size ||
       (uint64_t)v->addr+v->size>0x100000000ull || !valid_bytes(cpu,v->addr,v->size,v->expected))return 0;
    if(v->dependency_count>1024 || (v->dependency_count && !v->dependencies))return 0;
    for(unsigned j=0;j<v->dependency_count;++j){const NdsStaticValidationRange* d=&v->dependencies[j];
        if(!d->size || !d->expected || (uint64_t)d->addr+d->size>0x100000000ull ||
           !valid_bytes(cpu,d->addr,d->size,d->expected))return 0;}
    return 1;
}
static void block_report(void){
    if(blocks_enabled)fprintf(stderr,"DEV_BLOCKS calls=%llu continued=%llu direct=%llu stops=frame:%llu,cpu:%llu,stall:%llu,dma_halt:%llu,pc:%llu,irq:%llu,selection:%llu\n",
        block_calls,block_continued,block_direct,block_stops[0],block_stops[1],block_stops[2],block_stops[3],block_stops[4],block_stops[5],block_stops[6]);
}
int ivalice_block_continue(void){
    if(!block_active)return 0;
    const unsigned cpu=block_cpu;
    /* Commit the retired instruction exactly as run_one_body does after fn(). */
    require(steps==block_turn_steps+1,"native retirement");
    require(g_runtime_cycles>=cycles[cpu],"CPU cycle clock overflow");
    if(g_runtime_cycles==cycles[cpu]){require(g_runtime_cycles<UINT64_MAX,"CPU cycle clock overflow");++g_runtime_cycles;}
    cycles[cpu]=g_runtime_cycles;block_stopped=1;
    if(rb_fast)return rb_continue(cpu); /* region blocks: dev_region_blocks.inc */
    /* Between turns: frame-driven input/replay/observation work. */
    if(dev_video_frames()!=block_frame)return block_stop(0);
    /* Native slice: its device bound replaces the lockstep CPU choice. */
    if(slice_live){if(!slice_more(cpu))return block_stop(1);}
    else if(!done[cpu^1u]){
        const uint64_t arm9=cycles[0]/2,arm7=cycles[1];
        const unsigned chosen=arm9<arm7?0u:arm9>arm7?1u:(cycles[0]&1u)?1u:0u;
        if(chosen!=cpu)return block_stop(1);
    }
    const uint64_t ticks=cpu?cycles[1]:cycles[0]/2;
    if(ticks>=(dev_video_frames()*263u+192u)*2130u)return block_stop(0);
    /* The next turn's own decisions, in run_one_body order. A native slice's
     * continuation turn does not advance devices; with a DMA running it stops below. */
    if(!slice_live)advance_devices(cpu,0);
    if(!cpu && dev_geometry_stalled())return block_stop(2);
    if(dma.running_channels || halted[cpu])return block_stop(3);
    const uint32_t pc=g_cpu.R[15];const unsigned thumb=(g_cpu.cpsr>>5)&1u;
    if(dev_cpu_bank(g_cpu.cpsr)<0)return block_stop(4);
    if(!cpu && (native_search_mode || native_tp_mode) && native_search_tp_watch(pc,thumb))return block_stop(4);
    if(NATIVE_POLL_ANY && NATIVE_POLL_GATE(cpu,pc) && native_poll_watch(cpu,pc,thumb))return block_stop(4);
    if (!cpu && (is_spin_wait_loop(pc, thumb) || is_traced_screen_swap(pc, thumb))) return block_stop(4);
    if((pc==DEV_IRQ_RETURN && !thumb) || (pc==profile->stops[cpu].pc && thumb==profile->stops[cpu].thumb))return block_stop(4);
    if(!(g_cpu.cpsr&0x80u) && ivalice_ipc_irq_line(&ipc,cpu)>0)return block_stop(5);
    unsigned index=0;const NdsDispatchEntry* row=block_row(cpu,pc,thumb,&index);
    if(!row || row->fn!=block_fn)return block_stop(6);
    if(block_only[cpu] && block_only[cpu][index]){
        if(!block_row_live(cpu,pc,thumb,block_only[cpu][index]))return block_stop(6);
        block_stopped=0;block_turn_steps=steps;g_nds_unwinding=0;++block_continued;++block_direct;return 1;
    }
    const NdsDispatchEntry* selected=NULL;
    DevNativeSelection selection=native_index[cpu]?dev_native_select_indexed(native_index[cpu],&profile->banks[cpu],cpu,pc,thumb,valid_bytes,&selected):dev_native_select(&profile->banks[cpu],cpu,pc,thumb,valid_bytes,&selected);
    if(selection!=DEV_NATIVE_MATCH || selected->fn!=profile->blocks[cpu].verified[index])return block_stop(6);
    /* The ordinary next turn would run this same instruction: continue in place. */
    block_stopped=0;block_turn_steps=steps;g_nds_unwinding=0;++block_continued;return 1;
}
/* Native-mode cartridge page drain (docs/DEV_LOG_NATIVE_CARD_20261123.md).
 * IVALICE_DEV_NATIVE_CARD=1 replaces the rest of the ARM9 page loop at
 * DEV_NATIVE_CARD_LOOP with one step when every precondition holds, and charges
 * ARM9 the card model's remaining time for that page (guest instruction
 * counts then differ from reference mode). =shadow changes nothing: it predicts
 * each page at loop entry and compares the prediction when the real loop exits.
 * IVALICE_DEV_CARD_PAGES=1 logs every completed page in any mode. */
enum {NC_CODE=DEV_NATIVE_CARD_CHECKS,NC_DMA,NC_DEST,NC_REASONS};
/* mode: 0 off, 1 shadow, 2 native exact (A3, "=1": the loop's own instructions
 * in C, stopping wherever reference mode would do anything else), 3 native
 * page drain with the card model's ideal end ("=ideal", A1), 4 native page
 * drain with the exact polling end clock ("=end", A2). */
static unsigned native_card_mode,card_page_log;
static unsigned long long card_loop_entries, card_transfer_steps, card_words_read, card_transfer_ticks,
    card_fallbacks[NC_REASONS], card_matches, card_mismatches, card_checks_abandoned;
static unsigned long long card_instructions, card_short_steps;
/* A3 diagnostics: why each step stopped (other CPU, device, final read, exit)
 * and which device bound was the earliest (timer, raster, rtc, radio, geometry). */
static unsigned long long card_stop_reasons[5], card_device_limits[5];
static unsigned long long card_clock_matches, card_clock_mismatches, card_clock_interruptions;
static unsigned long long card_pages;static uint32_t card_page_digest;
static struct {unsigned pending;DevNativeCardPlan plan;DevCard card;uint32_t r[16],cpsr,irq;unsigned long long irq_entries;uint64_t exit_cycles;} nc_shadow;
static int native_card_code(void){
    for(unsigned i=0;i<DEV_NATIVE_CARD_WORDS;++i){uint32_t word=0;
        for(unsigned j=0;j<4;++j){const uint8_t* b=view(0,DEV_NATIVE_CARD_LOOP+4u*i+j,DEV_FETCH);if(!b)return 0;word|=(uint32_t)*b<<(8*j);}
        if(word!=dev_native_card_loop_words[i])return 0;
    }
    return 1;
}
/* Plain RAM/TCM words that a guest store reaches without any device effect. */
static int native_card_dest(const DevNativeCardPlan* plan){
    if(plan->destination&3u || (uint64_t)plan->destination+4ull*plan->words>0x04000000ull)return 0;
    for(unsigned i=0;i<4u*plan->words;++i)if(!view(0,plan->destination+i,DEV_DATA_WRITE))return 0;
    return 1;
}
/* need_dest: the page drains write ahead of time and need plain memory; A3
 * stores each word through write_bus at the same moment reference mode does. */
static int native_card_check(DevNativeCardPlan* plan,int need_dest){
    if (!native_card_code()) {
        ++card_fallbacks[NC_CODE];
        return 0;
    }
    card_sync();
    DevNativeCardCheck check=dev_native_card_plan(&card,g_cpu.R,cycles[0]/2,plan);
    if (check != DEV_NATIVE_CARD_OK) {
        ++card_fallbacks[check];
        return 0;
    }
    if (dma.running_channels) {
        ++card_fallbacks[NC_DMA];
        return 0;
    }
    if (need_dest && !native_card_dest(plan)) {
        ++card_fallbacks[NC_DEST];
        return 0;
    }
    return 1;
}
static int native_card_drain(void){
    DevNativeCardPlan plan;
    ++card_loop_entries;
    if(!native_card_check(&plan,1))return 0;
    /* A2: the clock the polling loop itself would reach (computed before the
     * card state changes); A1: the card model's ideal end of the page. */
    const uint64_t exit_cycles=native_card_mode==4?dev_native_card_exit_cycles(&card,cycles[0]):0;
    for(unsigned i=0;i<plan.words;++i)write_bus(plan.destination+4u*i,dev_native_card_word(&card,plan.first+i),4);
    dev_native_card_apply(&card,g_cpu.R,&g_cpu.cpsr,&plan);
    const uint64_t before=cycles[0];
    if(native_card_mode==4){require(exit_cycles>=cycles[0],"CPU cycle clock overflow");cycles[0]=exit_cycles;}
    else{const uint64_t charge=plan.end_ticks-cycles[0]/2;
        require(charge<=(UINT64_MAX-cycles[0])/2u,"CPU cycle clock overflow");cycles[0]+=2u*charge;}
    contexts[0]=g_cpu;
    ++card_transfer_steps;
    card_words_read += plan.words;
    card_transfer_ticks += (cycles[0] - before) / 2u;
    return 1;
}
static void native_card_store(void* context,uint32_t address,uint32_t value){(void)context;write_bus(address,value,4);}
/* A3: run loop instructions in C up to the next point where reference mode
 * would switch CPU, see a device event, or complete the transfer. */
static int native_card_exact(void){
    DevNativeCardPlan plan;
    ++card_loop_entries;
    if(!native_card_check(&plan,0))return 0;
    DevNativeCardBounds bounds;bounds.other_cycles=cycles[1];bounds.other_done=done[1];
    /* Earliest event that could change state the ARM9 observes (IRQ, DMA,
     * frame) or that reference mode orders against ARM9 turns: ARM9 timer
     * overflow, raster IRQ/scanline edge, RTC clock edge. A busy geometry
     * engine allows no run-ahead while its FIFO IRQ is enabled for ARM9 (GX
     * DMA is already excluded). The radio only changes ARM7-visible state;
     * ARM7 does not run during a step, and the stop performs the last skipped
     * ARM9 turn's device advance, so ARM7 sees the same radio state. */
    uint64_t tick=timer_deadline[0];unsigned bound=0;
    if(raster.next_irq_edge<tick){tick=raster.next_irq_edge;bound=1;}
    if(rtc.next_clock_edge<tick){tick=rtc.next_clock_edge;bound=2;}
    if((ipc.interrupt_enable[0]&(1u<<21)) && !dev_geometry_idle()){tick=0;bound=4;}
    /* Inside a native slice, behave exactly like the slice's own turns: ARM9
     * continues while slice_more() would (its budget, ARM9 timer deadline, raster
     * edge, video edge) regardless of ARM7, those turns skip the device advance
     * (the card is caught up at each card register access, as the step models),
     * and so the stop repeats no advance either. The yield hint inspects every
     * instruction, so with it on the guest loop runs instead. */
    if(slice_live){
        if(slice_yield_flags)return 0;
        bounds.other_done=1;tick=slice_budget;bound=0;
        if(card_long){const uint64_t w=card_long_bound();if(w>tick){++card_long_steps;card_long_ticks+=w-tick;tick=w;}}
        if(timer_deadline[0]<tick)tick=timer_deadline[0];
        if(raster.next_irq_edge<tick){tick=raster.next_irq_edge;bound=1;}
        if(slice_video_edge<tick)tick=slice_video_edge;
    }
    bounds.device_tick=tick;
    const unsigned position=card.position;uint64_t c=cycles[0],last=c;
    const unsigned retired=dev_native_card_step(&card,g_cpu.R,&g_cpu.cpsr,&c,&last,&bounds,native_card_store,NULL);
    ++card_stop_reasons[bounds.stop];
    if (bounds.stop == 2) ++card_device_limits[bound];
    /* Outside a slice, the last executed instruction's own turn advanced the devices. */
    if(!slice_live && last!=cycles[0]){cycles[0]=last;advance_devices(0,0);}
    cycles[0]=c;contexts[0]=g_cpu;
    ++card_transfer_steps;
    card_words_read += (card.position - position) / 4u;
    card_instructions += retired;
    if (retired < 4) ++card_short_steps;
    return 1;
}
static void native_card_shadow_hit(void){
    if(nc_shadow.pending){
        if(card.transfers==nc_shadow.card.transfers)return; /* every pass of the watched loop arrives here */
        ++card_checks_abandoned;
        nc_shadow.pending = 0; /* a new transfer began without reaching the exit */
    }
    ++card_loop_entries;
    DevNativeCardPlan plan;if(!native_card_check(&plan,1))return;
    nc_shadow.exit_cycles=dev_native_card_exit_cycles(&card,cycles[0]);
    nc_shadow.plan=plan;nc_shadow.card=card;memcpy(nc_shadow.r,g_cpu.R,sizeof(nc_shadow.r));nc_shadow.cpsr=g_cpu.cpsr;
    dev_native_card_apply(&nc_shadow.card,nc_shadow.r,&nc_shadow.cpsr,&plan);
    nc_shadow.irq=(card.auxiliary&0x4000u)!=0;nc_shadow.irq_entries=irq_entries[0];nc_shadow.pending=1;
}
static void native_card_mismatch(const char* field){
    if (++card_mismatches <= 8)
        fprintf(stderr, "DEV_NATIVE_CARD_MISMATCH page=%llu field=%s\n", card_matches + card_mismatches, field);
}
static void native_card_exit(void){
    if(nc_shadow.pending){
        const DevNativeCardPlan* plan=&nc_shadow.plan;const DevCard* want=&nc_shadow.card;const char* bad=NULL;
        nc_shadow.pending=0;
        for(unsigned i=0;i<plan->words && !bad;++i){uint32_t word=0;
            for(unsigned j=0;j<4;++j){const uint8_t* b=view(0,plan->destination+4u*i+j,DEV_DATA_READ);word|=(uint32_t)(b?*b:0)<<(8*j);}
            if(word!=dev_native_card_word(want,plan->first+i))bad="memory";}
        for(unsigned i=0;i<16 && !bad;++i)if(g_cpu.R[i]!=nc_shadow.r[i])bad="registers";
        if(!bad && (g_cpu.cpsr>>28)!=(nc_shadow.cpsr>>28))bad="flags";
        if(!bad && (card.busy!=want->busy || card.ready!=want->ready || card.position!=want->position || card.length!=want->length ||
                    card.latch!=want->latch || card.words!=want->words || card.rom_words!=want->rom_words ||
                    card.transfers!=want->transfers || card.control!=want->control || memcmp(card.command,want->command,sizeof(card.command))))bad="card";
        if(!bad){unsigned seen=((ipc.interrupt_flags[0]>>19)&1u) || irq_entries[0]!=nc_shadow.irq_entries || (card.irq[0]&(1u<<19));
            if(seen!=nc_shadow.irq)bad="irq";}
        if (bad)
            native_card_mismatch(bad);
        else
            ++card_matches;
        /* A2 check: the predicted exit clock, on pages with no IRQ inside the loop. */
        if (irq_entries[0] != nc_shadow.irq_entries)
            ++card_clock_interruptions;
        else if (cycles[0] == nc_shadow.exit_cycles)
            ++card_clock_matches;
        else if (++card_clock_mismatches <= 8)
            fprintf(stderr, "DEV_NATIVE_CARD_CLOCK_MISMATCH predicted=%llu actual=%llu\n",
                    (unsigned long long)nc_shadow.exit_cycles, (unsigned long long)cycles[0]);
    }
    if(card_page_log){
        uint32_t rom=0,hash=2166136261u;const uint32_t dest=g_cpu.R[5];
        for(unsigned i=1;i<5;++i)rom=(rom<<8)|card.command[i];
        for(unsigned i=0;i<0x200;++i){const uint8_t* b=view(0,dest+i,DEV_DATA_READ);hash=(hash^(b?*b:0u))*16777619u;}
        uint32_t record[4];record[0]=rom;record[1]=dest;record[2]=0x200u;record[3]=hash;
        for(unsigned i=0;i<16;++i)card_page_digest=(card_page_digest^(uint8_t)(record[i/4]>>(8*(i%4))))*16777619u;
        fprintf(stderr,"DEV_CARD_PAGE n=%llu rom=%08x dest=%08x len=512 fnv=%08x\n",++card_pages,rom,dest,hash);
    }
}
static void native_card_report(void){
    if(native_card_mode)
        fprintf(
            stderr,
            "DEV_NATIVE_CARD mode=%s hits=%llu pages=%llu words=%llu charged_ticks=%llu "
            "fallbacks=registers:%llu,card:%llu,serial:%llu,code:%llu,dma:%llu,dest:%llu shadow_match=%llu shadow_mismatch=%llu shadow_abandoned=%llu shadow_pending=%u "
            "clock_match=%llu clock_mismatch=%llu clock_irq=%llu exact_instructions=%llu exact_short_steps=%llu\n",
            native_card_mode == 1   ? "shadow"
            : native_card_mode == 2 ? "native-exact"
            : native_card_mode == 3 ? "native-ideal"
                                    : "native-end",
            card_loop_entries, card_transfer_steps, card_words_read, card_transfer_ticks,
            card_fallbacks[DEV_NATIVE_CARD_REGISTERS], card_fallbacks[DEV_NATIVE_CARD_STATE],
            card_fallbacks[DEV_NATIVE_CARD_SERIAL], card_fallbacks[NC_CODE], card_fallbacks[NC_DMA],
            card_fallbacks[NC_DEST], card_matches, card_mismatches, card_checks_abandoned, nc_shadow.pending,
            card_clock_matches, card_clock_mismatches, card_clock_interruptions, card_instructions,
            card_short_steps);
    if(native_card_mode==2)
        fprintf(stderr,
                "DEV_NATIVE_CARD_EXACT stops=other_cpu:%llu,device:%llu,final_read:%llu,exit:%llu "
                "device_bound=timer:%llu,raster:%llu,rtc:%llu,radio:%llu,geometry:%llu\n",
                card_stop_reasons[1], card_stop_reasons[2], card_stop_reasons[3], card_stop_reasons[4],
                card_device_limits[0], card_device_limits[1], card_device_limits[2], card_device_limits[3],
                card_device_limits[4]);
    if(card_page_log)fprintf(stderr,"DEV_CARD_PAGES count=%llu digest=%08x\n",card_pages,card_page_digest);
}
#include "dev_region_blocks.inc"
/* Tight4 inline store (dev_region_lean.h): the code-write watch's full answer for a store
 * whose line is marked in its filter (rb_note_write does nothing for an unmarked one). */
void ivalice_bus_store_watched(const uint8_t* first,const uint8_t* last){rb_note_write(first,last);}
static unsigned run_one_body(unsigned cpu,int reuse_context){
    active=cpu;g_nds_active=(NdsCpu)cpu;
    /* IVALICE_DEV_FRAME_PROFILE_DETAIL: time every 16th ARM9 continuation turn by phase. */
    const unsigned ft=fprof_detail && !cpu && slice_skip_advance && !(++fprof_turn_n&15u);
    const uint64_t ft0=ft?dev_fprof_now():0;uint64_t ft1=0,ft2=0;const unsigned long long ft_steps=steps;
    if(!reuse_context)g_cpu=contexts[cpu];
    if(slice_skip_advance){
        /* Native slice continuation turn: devices advanced at the slice's first turn. */
    }else if(dev_perf_cpu_active){
        dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);
        if(dev_perf_cpu_device_enabled){
            advance_devices(cpu,1);
        }else{
            advance_devices(cpu,0);
        }
        dev_perf_cpu_phase_end(DEV_CPU_DEVICE);
    }else if(dev_fprof.on){
        const DevFprofMark mark=dev_fprof_enter();advance_devices(cpu,0);dev_fprof_leave(cpu?DEV_FPROF_DEVICE7:DEV_FPROF_DEVICE9,mark);
    }else{
        advance_devices(cpu,0);
    }
    if(!cpu && dev_geometry_stalled()){
        require(profile->cycle_scheduler,"geometry stall requires cycle scheduler");
        require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");
        unsigned ticks=dev_geometry_stall_ticks();if(ticks>64)ticks=64;
        require(cycles[0]<=UINT64_MAX-(uint64_t)ticks*2,"geometry stall clock overflow");
        cycles[0]+=(uint64_t)ticks*2;geometry_stall_ticks+=ticks;return DEV_CPU_PATH_GX;
    }
    /* Either CPU's turn can latch an ARM9 geometry request. */
    if(dma.running_channels && run_dma(cpu))return DEV_CPU_PATH_DMA;
    if(halted[cpu]){
        /* Halt wake and exception delivery are distinct. ARM7 ignores IME/I
         * for wake; ARM9 WFI requires IME. All device clocks keep running.
         * Fixed64-system-tick idle slices are a declared coarse approximation. */
        if((ipc.interrupt_enable[cpu]&ipc.interrupt_flags[cpu]) && (cpu || ipc.master_enable[0])){
            halted[cpu]=0;++halt_wakes[cpu];
        }else{
            require(idle_operations<(limit>1000000u?limit:1000000u),"halt idle limit");++idle_operations;
            if(!(idle_operations&1023u))require(dev_elapsed_seconds()<dev_wall_seconds(),"wall time limit");
            const uint64_t hop=slice_halt_jump?slice_halt_hop(cpu):64u; /* native slice halt jump only */
            uint64_t ticks=hop*(cpu?1u:2u);require(cycles[cpu]<=UINT64_MAX-ticks,"CPU cycle clock overflow");
            cycles[cpu]+=ticks;halt_ticks[cpu]+=hop;return DEV_CPU_PATH_HALT;
        }
    }
    uint32_t pc=g_cpu.R[15];unsigned thumb=(g_cpu.cpsr>>5)&1u;
    /* dev_cpu_bank depends only on the mode bits: ask again only when they differ from the
     * last mode that passed (slow frames 2; same decision). */
    if((g_cpu.cpsr&31u)!=turn_mode_ok){require(dev_cpu_bank(g_cpu.cpsr)>=0,"invalid CPU mode");turn_mode_ok=g_cpu.cpsr&31u;}
    if(pc==DEV_IRQ_RETURN && !thumb){return_irq(cpu);return DEV_CPU_PATH_IRQ_RETURN;}
    if(pc==profile->stops[cpu].pc && thumb==profile->stops[cpu].thumb){done[cpu]=1;return DEV_CPU_PATH_STOP;}
    /* ivalice_ipc_irq_line is >0 only if master && (IF & IE) (otherwise 0, or -1 for an
     * invalid state): the cheap test first gives the same decision (slow-frames). */
    if(!(g_cpu.cpsr&0x80u) && ipc.master_enable[cpu] && (ipc.interrupt_flags[cpu]&ipc.interrupt_enable[cpu]) &&
       ivalice_ipc_irq_line(&ipc,cpu)>0){enter_irq(cpu);return DEV_CPU_PATH_IRQ_ENTER;}
    /* Native-mode card page: pending IRQs above are taken first. */
    if(!cpu && !thumb && (native_card_mode || card_page_log)){
        if(pc==DEV_NATIVE_CARD_LOOP && native_card_mode==2){if(native_card_exact())return DEV_CPU_PATH_NATIVE;}
        else if(pc==DEV_NATIVE_CARD_LOOP && native_card_mode>=3){if(native_card_drain())return DEV_CPU_PATH_NATIVE;}
        else if(pc==DEV_NATIVE_CARD_LOOP && native_card_mode==1)native_card_shadow_hit();
        else if(pc==DEV_NATIVE_CARD_EXIT)native_card_exit();
    }
    const NdsDispatchEntry* selected=NULL;
    /* Native table search / touch-panel wait: pending IRQs above are taken first. */
    if(!cpu && (native_search_mode || native_tp_mode) && NATIVE_SEARCH_TP_GATE(pc)){unsigned path=0;if(native_search_tp_turn(pc,thumb,&path))return path;}
    /* Widescreen terrain (IVALICE_DEV_WIDE_TERRAIN): widen the box, then run the guest routine. */
    if(wide_terrain && !cpu && !thumb && pc==WIDE_TERRAIN_TEST)wide_terrain_hit();
    if (!cpu && is_spin_wait_loop(pc, thumb) && spin_wait_turn()) return DEV_CPU_PATH_NATIVE;
    if (!cpu && is_traced_screen_swap(pc, thumb)) trace_screen_swap();
    /* Native-mode MI routine entry/return check; pending IRQs above are taken first. */
    if(native_mi_mode && !cpu && native_mi_turn(pc,thumb))return DEV_CPU_PATH_NATIVE;
    /* Native geometry / save-chip SPI busy waits (census or exact loop step). */
    if(NATIVE_POLL_ANY && NATIVE_POLL_GATE(cpu,pc) && native_poll_turn(cpu,pc,thumb))return DEV_CPU_PATH_NATIVE;
    if(native_adpcm_mode && !cpu && native_adpcm_turn(pc,thumb))return DEV_CPU_PATH_NATIVE;
    if(native_scan_mode && !cpu && native_scan_turn(pc,thumb))return DEV_CPU_PATH_NATIVE;
    if(ft)ft1=dev_fprof_now();
    if(dev_perf_cpu_active)dev_perf_cpu_phase_begin(DEV_CPU_SELECT);
    /* Region entry without selecting (rb_turn_entry, with IVALICE_DEV_BLOCKS_CHAIN): the
     * selection's answer is known while the region holding pc is runnable. */
    const DevChainSlot* const entry=rb_chain_on && blocks_enabled?rb_turn_entry(cpu,pc,thumb,&selected):NULL;
    DevNativeSelection selection=entry?DEV_NATIVE_MATCH:gen_mode?gen_select(cpu,pc,thumb,&selected): /* write generations only */
        native_index[cpu]?dev_native_select_indexed(native_index[cpu],&profile->banks[cpu],cpu,pc,thumb,valid_bytes,&selected):dev_native_select(&profile->banks[cpu],cpu,pc,thumb,valid_bytes,&selected);
    if(dev_perf_cpu_active)dev_perf_cpu_phase_end(DEV_CPU_SELECT);
    require(selection!=DEV_NATIVE_BAD_FUNCTION,"missing native function");
    require(selection!=DEV_NATIVE_BAD_DEPENDENCIES,"invalid native dependency list");
    if(profile->missing_copy && (selection==DEV_NATIVE_CODE_CHANGED || selection==DEV_NATIVE_DEPENDENCY_CHANGED))observe_native_copy(cpu,pc,thumb);
    require(selection!=DEV_NATIVE_DEPENDENCY_CHANGED,"changed or unmapped native dependency");
    require(selection!=DEV_NATIVE_CODE_CHANGED,"changed or unmapped compiled code");
    if(selection==DEV_NATIVE_MATCH){
        void (*fn)(void)=selected->fn;unsigned block=0;
        if(entry){ /* rb_turn_entry: the row and region the ordinary decision below would reach (memo slot) */
            rb_enter_runnable(cpu,entry->region);fn=entry->fn;block=1;
        }else if(blocks_enabled && profile->blocks[cpu].count){
            unsigned index=0;const NdsDispatchEntry* row=rb_block_row(cpu,selected,pc,thumb,&index);
            if(row && profile->blocks[cpu].verified[index]==selected->fn && (!rb_fast || rb_enter(cpu,index))){fn=row->fn;block=1;}
        }
        if(rb_counts_path)rb_count(cpu,selected); /* IVALICE_DEV_ROW_COUNTS only */
        g_runtime_cycles=cycles[cpu];
        g_nds_unwinding=0;unsigned long long before=steps;
        if(block){block_active=1;block_cpu=cpu;block_fn=fn;block_stopped=0;block_turn_steps=before;block_frame=dev_video_frames();++block_calls;}
        if(dev_perf_cpu_active)dev_perf_cpu_phase_begin(DEV_CPU_NATIVE_FN);
        if(ft)ft2=dev_fprof_now();
        fn();
        /* Region-to-region chaining (IVALICE_DEV_BLOCKS_CHAIN, rb_chain): a trampoline, so
         * region functions never nest. rb_left is set only by a region's leave. */
        while(block && rb_left){
            rb_left=0;
            void (*next)(void)=rb_chain_on?rb_chain(cpu):NULL;
            if(!next)break;
            next();
        }
        if(ft)fprof_turn(ft0,ft1,ft2,dev_fprof_now(),block,steps-ft_steps);
        if(dev_perf_cpu_active)dev_perf_cpu_phase_end(DEV_CPU_NATIVE_FN);
        if(block){
            block_active=0;rb_running=0;ivalice_region_lean_v1.ok=0;
            /* A boundary that declined to continue already committed its instruction. */
            if(block_stopped){if(!slice_ctx_defer)contexts[cpu]=g_cpu;return DEV_CPU_PATH_NATIVE;}
            before=block_turn_steps;
        }
        require(steps==before+1,"native retirement");
        /* Both selectors return a pointer into the validated bank's original rows. */
        if(dev_perf_cpu_active && dev_perf_native_enabled)
            dev_perf_native_entry(cpu,(unsigned)(selected-profile->banks[cpu].entries),pc,thumb);
        if(profile->cycle_scheduler){
            require(g_runtime_cycles>=cycles[cpu],"CPU cycle clock overflow");
            if(g_runtime_cycles==cycles[cpu]){require(g_runtime_cycles<UINT64_MAX,"CPU cycle clock overflow");++g_runtime_cycles;}
        }
        if(!slice_ctx_defer)contexts[cpu]=g_cpu;
        cycles[cpu]=g_runtime_cycles;
        if(!profile->cycle_scheduler)dev_video_time(cycles[0]/2>cycles[1]?cycles[0]/2:cycles[1]);
        return DEV_CPU_PATH_NATIVE;
    }
    if(profile->missing_copy)observe_native_copy(cpu,pc,thumb);
    dev_fail("missing native code");
}
static unsigned run_one(unsigned cpu,int reuse_context){
    if(!dev_perf_cpu_enabled)return run_one_body(cpu,reuse_context);
    dev_perf_cpu_begin(cpu);
    unsigned path=run_one_body(cpu,reuse_context);
    dev_perf_cpu_end(path);
    return path;
}
#include "dev_frame_profile.inc"
/* ===== Native slice scheduler, part 2 of 2: the slice loop =====
 * The caller chose `cpu` with the reference rule (lower clock runs). Its first
 * turn is an ordinary full turn, devices included. Later turns of the same slice
 * skip the device advance (unless a DMA runs) and reuse the live CPU context,
 * which every turn path leaves equal to contexts[cpu]. The slice ends at a frame
 * change (so input replay, stepping and RAM tools act between turns exactly as in
 * the reference), at the budget or a device edge (slice_more), or when the CPU
 * halts, stalls on geometry or reaches its stop address. Since the lagging CPU
 * always runs and spends at most one budget, the CPUs drift apart by at most one
 * slice plus one instruction (tests/dev_native_slice_test.c). */
static unsigned slice_run(unsigned cpu,int reuse_context){
    if(dev_fprof.on)return fprof_slice(cpu,reuse_context); /* IVALICE_DEV_FRAME_PROFILE only */
    double time_start=0;unsigned time_kind=0;unsigned long long time_turns=0;
    if(slice_time_on){
        const uint32_t pc=reuse_context?g_cpu.R[15]:contexts[cpu].R[15];
        time_kind=cpu?1u:pc-slice_time_lo<=slice_time_hi-slice_time_lo?2u:0u;time_turns=slice_turns;time_start=dev_elapsed_seconds();
    }
    const unsigned path=slice_run_body(cpu,reuse_context);
    if(slice_time_on){slice_time_seconds[time_kind]+=dev_elapsed_seconds()-time_start;++slice_time_count[time_kind];slice_time_turns[time_kind]+=slice_turns-time_turns;}
    return path;
}
static unsigned slice_run_body(unsigned cpu,int reuse_context){
    const uint64_t start=slice_now(cpu),frame=dev_video_frames();
    slice_budget=dev_native_slice_budget(start,slice_ticks);slice_video_edge=dev_native_slice_video_edge(start);slice_frame=frame;
    slice_live=1;++slice_count;++slice_turns;
    slice_pending_yield=slice_yielded=0;dev_native_slice_spin_reset(&slice_spin,slice_writes,steps);
    slice_ctx_defer=rb_chain_on==1;
    unsigned path=run_one(cpu,reuse_context);
    for(;;){
        unsigned reason;
        if(path==DEV_CPU_PATH_STOP || done[cpu])reason=5;
        else if(path==DEV_CPU_PATH_GX)reason=4;
        else if(path==DEV_CPU_PATH_HALT || halted[cpu])reason=3;
        else if(dev_video_frames()!=frame)reason=0;
        else if(slice_now(cpu)>=slice_budget)reason=1;
        else if(!slice_more(cpu))reason=slice_yielded?6u:2u;
        else{
            slice_skip_advance=!dma.running_channels;slice_skipped+=slice_skip_advance;
            path=run_one(cpu,1);slice_skip_advance=0;++slice_turns;
            continue;
        }
        ++slice_ends[reason];
        if(rb_slice_log)rb_slice_log_line(cpu,start,reason,path); /* IVALICE_DEV_SLICE_LOG diagnostic only */
        break;
    }
    /* The region turns of the slice left their CPU context in g_cpu only (slice_ctx_defer). */
    if(slice_ctx_defer){contexts[cpu]=g_cpu;slice_ctx_defer=0;}
    else if(rb_chain_on==2 && memcmp(&contexts[cpu],&g_cpu,sizeof(g_cpu)))dev_fail("slice end: saved CPU context differs from the live one");
    slice_live=0;
    return path;
}
/* ===== end of native slice part 2 ===== */
/* Mod loader (docs/DESIGN_MOD_LOADER_01.md). Off unless IVALICE_MODS_DIR names
 * a folder holding the planner's ivalice-mods.plan; a missing or invalid plan
 * stops the run rather than silently playing without mods. A plan with no
 * patches installs no wrapper, so the cartridge source stays the original. */
static DevMods* mods;
static DevCardSource mods_wrap(DevCardSource source){
    const char* dir=getenv("IVALICE_MODS_DIR");
    if(!dir || !*dir)return source;
    char path[4096],err[256];
    int n=snprintf(path,sizeof(path),"%s/%s",dir,DEV_MODS_PLAN_NAME);
    require(n>0 && (size_t)n<sizeof(path),"IVALICE_MODS_DIR path too long");
    mods=dev_mods_load_file(path,source,err,sizeof(err));
    if(!mods){fprintf(stderr,"DEV_MODS error=\"%s\" plan=%s\n",err,path);require(0,"mod plan refused");}
    fprintf(stderr,"DEV_MODS plan=%016llx modset=%016llx patches=%u wrapper=%s\n",
            (unsigned long long)dev_mods_plan_hash(mods),(unsigned long long)dev_mods_modset_id(mods),
            dev_mods_patch_count(mods),dev_mods_patch_count(mods)?"on":"off");
    return dev_mods_patch_count(mods)?dev_mods_source(mods):source;
}
/* The repair is outside of the mods, so it sees a mod's portrait and leaves that alone. */
static DevPortraitRepair portrait_repair;
static DevCardSource game_cartridge(DevCardSource source){
    return dev_portrait_repair_source(&portrait_repair,mods_wrap(source),dev_portrait_gilmunto);
}
void dev_boot_shutdown(void){
    dev_mods_free(mods);mods=NULL;
    for(unsigned cpu=0;cpu<2;++cpu){dev_native_index_destroy(native_index[cpu]);native_index[cpu]=NULL;free((void*)block_only[cpu]);block_only[cpu]=NULL;}
    dev_step_shutdown();step_control=0;step_buttons=0;step_touch=(DevTouch){0};
    dev_window_destroy(host_window);host_window=NULL;
    dev_video_shutdown();
    for(unsigned i=0;i<16;++i){free(memory[i]);memory[i]=NULL;}
    profile=NULL;
}
/* Developer-only limit overrides; each may only LOWER the built-in limit (quick tests of the
 * limits themselves). Ignored in a player session. */
static unsigned long long lower_only(const char* name,unsigned long long current){
    const char* v=getenv(name);if(!v || !*v)return current;
    char* end=NULL;errno=0;unsigned long long n=strtoull(v,&end,10);
    if(!(*v>='0' && *v<='9' && !*end && errno!=ERANGE && n>0 && n<=current)){
        fprintf(stderr,"%s=%s: must be a whole number from 1 to %llu\n",name,v,current);dev_fail("invalid developer limit override");
    }
    return n;
}
static void run_limits_setup(void){
    const char* s=getenv("IVALICE_DEV_PLAYER_SESSION");
    player_session=s && !strcmp(s,"1");ipc_events_retired=0;
    int lowered=0;
    if(player_session){
        require(dev_window_requested() && !input_replay.count && !replay_tail_frames,"player session requires an interactive window without input replay");
        limit=ULLONG_MAX;dev_set_wall_unlimited();ipc.event_limit=UINT32_MAX;
    }else{
        unsigned long long n=lower_only("IVALICE_DEV_INSTRUCTION_LIMIT",limit);lowered|=n!=limit;limit=n;
        const unsigned long long wall=(unsigned long long)dev_wall_seconds();
        n=lower_only("IVALICE_DEV_WALL_SECONDS",wall);lowered|=n!=wall;require(dev_set_wall_seconds((unsigned)n),"invalid wall time override");
        n=lower_only("IVALICE_DEV_IPC_EVENT_LIMIT",ipc.event_limit);lowered|=n!=ipc.event_limit;ipc.event_limit=(uint32_t)n;
    }
    if(player_session || lowered)
        fprintf(stderr,"DEV_RUN_LIMITS player_session=%u instructions=%llu wall_seconds=%.0f ipc_events=%u\n",
                player_session,limit,dev_wall_seconds(),ipc.event_limit);
}
#include "dev_snapshot.inc" /* developer save states (IVALICE_DEV_SNAPSHOT_AT / IVALICE_DEV_RESUME_FROM) */
void dev_boot_run(const DevBootProfile* p,DevBootReport* report){
    require(p && report && p->name && p->ram && p->ram_count>0 && p->ram_count<=16 && p->images && p->image_count>0 && p->image_count<=32 && p->instruction_limit>0 && p->instruction_limit<=DEV_MAX_NATIVE_INSTRUCTIONS,"invalid boot descriptor");
    dev_boot_shutdown();profile=p;dev_cp15_reset(&cp15);dev_dma_reset(&dma);dev_card_reset(&card);geometry_stall_ticks=0;
    if(p->card_backup.context)check_card(dev_card_bind_serial(&card,p->card_backup));
    if(p->card_source.read)check_card(dev_card_bind(&card,game_cartridge(p->card_source)));
    dev_timer_reset(&timers);memset(timer_now,0,sizeof(timer_now));memset(timer_deadline,0,sizeof(timer_deadline));card_seen=card_hold_until=wifi_seen=0;dev_spi_reset(&spi);dev_math_reset(&maths);dev_raster_reset(&raster);dev_input_reset(&input);dev_rtc_reset(&rtc);require(dev_rtc_seed_host(&rtc),"host RTC calendar unavailable");dev_audio_reset();dma_bus=0;
    active=0;steps=thumb_steps=mmio_writes=calls=irq_operations=0;done[0]=done[1]=0;
    window_changes=window_pressed_reads=0;
    native_watchdog_samples=0;
    memset(&input_replay,0,sizeof(input_replay));live_buttons=0;
    memset(&live_touch,0,sizeof(live_touch));
    replay_tail_frames=0;
    memory_instruction_count=memory_bus_count=0;
    memory_watch_ready=0;memory_watch_count=0;memory_watch_pointer=NULL;
    watch_window_active=watch_instruction_count=watch_bus_count=0;watch_bus_first=0;
    dev_wifi_reset(&wifi);
    memset(halted,0,sizeof(halted));idle_operations=0;
    memset(halt_entries,0,sizeof(halt_entries));memset(halt_wakes,0,sizeof(halt_wakes));memset(halt_ticks,0,sizeof(halt_ticks));
    wifi_wait=0x30;post_flag[0]=post_flag[1]=1; /* explicit post-loader compatibility state */
    memset(irq_depth,0,sizeof(irq_depth));memset(irq_entries,0,sizeof(irq_entries));memset(irq_returns,0,sizeof(irq_returns));
    last_bus_width=0;
    g_insn_count[0]=g_insn_count[1]=0;cycles[0]=cycles[1]=0;limit=p->instruction_limit;
    require(dev_set_wall_seconds(p->wall_seconds),"invalid wall time profile");
    require(p->cycle_scheduler<=1,"invalid cycle scheduler profile");
    require(p->empty_gba_slot<=1,"invalid empty GBA slot profile");
    require(p->native_irq<=1,"invalid native IRQ profile");
    require(p->virtual_spi_settings<=1,"invalid virtual SPI settings profile");
    require(p->memory_trace<=1,"invalid memory trace profile");
    require(p->memory_watch_kind<=3 && (!p->memory_watch_kind || p->memory_trace),"invalid memory watch profile");
    require(p->memory_watch_trigger<=128 && (!p->memory_watch_trigger || p->memory_watch_kind),"invalid memory watch trigger");
    require(p->memory_watch_reads<=1 && (!p->memory_watch_reads || p->memory_watch_kind),"invalid memory watch access");
    for(unsigned c=0;c<2;++c){
        require(p->copy_source_image[c]<=p->image_count,"invalid copy source image");
        if(p->copy_source_image[c])require((p->images[p->copy_source_image[c]-1].cpu_mask&(1u<<c))!=0,"copy source image hidden from CPU");
    }
    if(p->virtual_spi_settings){dev_spi_enable_virtual_settings(&spi);require(dev_flash_enable_radio(&spi),"virtual radio defaults unavailable");require(dev_wifi_seed(&wifi,spi.radio,sizeof(spi.radio)),"virtual WiFi calibration unavailable");}
    require(p->ds_wram<=1 && p->initial_wramcnt<=3,"invalid WRAM profile");wram_control=p->initial_wramcnt;
    require(p->main_ram_mirrors<=1,"invalid main RAM mirror profile");
    unsigned main_cpus=0,shared_backing=0,private_backing=0;
    size_t total=0;
    for(size_t i=0;i<p->ram_count;++i){
        const DevRamRegion* r=&p->ram[i];
        require(r->size && r->cpu_mask && !(r->cpu_mask&~3u) && r->permissions && !(r->permissions&~7u) && (uint64_t)r->base+r->size<=0x100000000ull,"invalid RAM region");
        require(r->size<=32u*1024u*1024u-total,"RAM allocation limit");total+=r->size;
        for(size_t j=0;j<i;++j){const DevRamRegion* b=&p->ram[j];
            require(!(r->cpu_mask&b->cpu_mask) || (uint64_t)r->base+r->size<=b->base || (uint64_t)b->base+b->size<=r->base,"ambiguous RAM mapping");}
        if(p->main_ram_mirrors && r->base<0x03000000u && (uint64_t)r->base+r->size>0x02000000ull){
            require(r->base==0x02000000u && r->size==0x400000u,"ambiguous main RAM mirror profile");main_cpus|=r->cpu_mask;
        }
        if(p->ds_wram && r->base<0x04000000u && (uint64_t)r->base+r->size>0x03000000ull){
            if(r->base==0x03000000 && r->size==0x8000 && r->cpu_mask==3)++shared_backing;
            else if(r->base==0x03800000 && r->size==0x10000 && r->cpu_mask==2)++private_backing;
            else dev_fail("ambiguous WRAM backing profile");
        }
        memory[i]=(uint8_t*)calloc(r->size,1);require(memory[i]!=NULL,"RAM allocation failed");
    }
    require(!p->main_ram_mirrors || main_cpus==3,"missing mirrored main RAM backing");
    require(!p->ds_wram || (shared_backing==1 && private_backing==1),"missing physical WRAM backing");
    if(p->memory_watch_kind){
        uint32_t off=p->memory_watch_offset;
        if(p->memory_watch_kind==3){
            require(p->memory_watch_backing<p->ram_count && (uint64_t)off+4<=p->ram[p->memory_watch_backing].size,"memory watch outside RAM backing");
            memory_watch_pointer=memory[p->memory_watch_backing]+off;
        }else{
            size_t size=p->memory_watch_kind==1?sizeof(cp15.itcm):sizeof(cp15.dtcm);
            require((uint64_t)off+4<=size,"memory watch outside TCM backing");memory_watch_pointer=(p->memory_watch_kind==1?cp15.itcm:cp15.dtcm)+off;
        }
        memory_watch_initial=trace_word_value();memory_watch_ready=1;
    }
    for(size_t i=0;i<p->image_count;++i){
        const DevImageSegment* s=&p->images[i];
        require(s->bytes && s->size && s->cpu_mask && !(s->cpu_mask&~3u),"invalid image segment");
        for(unsigned cpu=0;cpu<2;++cpu)if(s->cpu_mask&(1u<<cpu)){
            uint8_t* dest=locate_physical(cpu,s->address,s->size,DEV_R);require(dest!=NULL,"image outside mapped RAM");
            unsigned long long watch=trace_word_start(1,cpu,0,s->address,dest,s->size);memcpy(dest,s->bytes,s->size);trace_word_finish(watch);}
    }
    ipc=p->ipc;require(ivalice_ipc_validate(&ipc)==IVALICE_IPC_OK,"initial IPC state");
    require(ivalice_exmem_init(&exmem,&p->exmem)==IVALICE_EXMEM_OK,"initial EXMEM state");
    check_card(dev_card_owner(&card,(exmem.shared>>11)&1u));
    for(unsigned c=0;c<2;++c){
        require(p->banks[c].entries && p->banks[c].count && p->banks[c].compiled_cpu && p->banks[c].compiled_cpu()==c,"CPU bank identity");
        unsigned versions=1;
        for(unsigned i=0;i<p->banks[c].count;++i){
            const NdsDispatchEntry* e=&p->banks[c].entries[i];
            require(e->thumb<=1 && !(e->addr&(e->thumb?1u:3u)),"invalid native entry address/mode");
            if(i){const NdsDispatchEntry* before=e-1;
                require(before->addr<e->addr || (before->addr==e->addr && before->thumb<=e->thumb),"native bank must be sorted");
                versions=before->addr==e->addr && before->thumb==e->thumb?versions+1:1;
                require(versions<=65,"native bank version limit");}
        }
        require((p->cpu[c].cpsr&31u)==31u && p->stops[c].thumb<=1,"post-loader SYS mode required");
        contexts[c]=p->cpu[c];
    }
    {
        const char* option=getenv("IVALICE_DEV_NATIVE_INDEX");unsigned use_index=0;
        if(option && *option && strcmp(option,"off")){
            require(!strcmp(option,"direct"),"native index must be off or direct");use_index=1;
        }
        if(use_index)for(unsigned cpu=0;cpu<2;++cpu){
            native_index[cpu]=dev_native_index_create(&p->banks[cpu],cpu);
            fprintf(stderr,"DEV_NATIVE_INDEX cpu=%u requested=%s active=%u rows=%u bytes=%llu\n",cpu,option,native_index[cpu]!=NULL,p->banks[cpu].count,(unsigned long long)dev_native_index_bytes(native_index[cpu]));
        }
    }
    dev_video_reset();dev_video_set_hblank_callback(request_hblank_dma);dev_video_set_vblank_callback(request_vblank_dma);
    if(dev_perf_native_enabled)dev_perf_native_prepare(p->banks[0].count,p->banks[1].count);
    g_nds_fast_limit=~0ull;g_insn_hook_armed=1;
    native_search_tp_init();
    wide_terrain_init();
    spin_wait_init();
    {
        const char* mi=getenv("IVALICE_DEV_NATIVE_MI");const char* math=getenv("IVALICE_DEV_NATIVE_MATH");
        native_mi_mode=!mi || !*mi?0u:!strcmp(mi,"shadow")?1u:!strcmp(mi,"1")?2u:3u;
        require(native_mi_mode<3,"IVALICE_DEV_NATIVE_MI must be shadow or 1");
        require(!math || !*math || !strcmp(math,"1"),"IVALICE_DEV_NATIVE_MATH must be 1");
        native_math=math && !strcmp(math,"1");maths.immediate=native_math;
        memset(memory_calls, 0, sizeof(memory_calls));
        memset(memory_completed, 0, sizeof(memory_completed));
        memset(memory_fallbacks, 0, sizeof(memory_fallbacks));
        memset(memory_refused_regions, 0, sizeof(memory_refused_regions));
        memory_refusals_logged = 0;
        memory_bytes_written = memory_cycles = memory_guest_instructions = memory_matches = memory_mismatches =
            memory_interruptions = memory_checks_abandoned = 0;
        if(nm_shadow.pending)dev_native_mi_shadow_end(&nm_shadow.overlay);
        memset(&nm_shadow,0,sizeof(nm_shadow));
        if(native_mi_mode || native_math)fprintf(stderr,"DEV_NATIVE_MI requested=%s native_math=%u\n",mi && *mi?mi:"off",native_math);
        /* Device-level "complete at once" switches (docs/DEV_LOG_NATIVE_GX_SPI_20261123.md). */
        const char* gx_option=getenv("IVALICE_DEV_NATIVE_GXWAIT");const char* spi_option=getenv("IVALICE_DEV_NATIVE_SPI");
        native_gxwait=!gx_option || !*gx_option?0u:!strcmp(gx_option,"census")?1u:!strcmp(gx_option,"1")?2u:3u;
        require(native_gxwait<3,"IVALICE_DEV_NATIVE_GXWAIT must be census or 1");
        require(!native_gxwait || dev_geometry_enabled(),"IVALICE_DEV_NATIVE_GXWAIT needs the software 3D device");
        native_spi=!spi_option || !*spi_option?0u:!strcmp(spi_option,"1")?1u:!strcmp(spi_option,"exact")?2u:3u;
        require(native_spi<3,"IVALICE_DEV_NATIVE_SPI must be 1 or exact");
        card.serial_immediate=native_spi==1;
        const char* ram_option=getenv("IVALICE_DEV_NATIVE_RAMPOLL");
        native_rampoll=!ram_option || !*ram_option?0u:!strcmp(ram_option,"census")?1u:!strcmp(ram_option,"1")?2u:3u;
        require(native_rampoll<3,"IVALICE_DEV_NATIVE_RAMPOLL must be census or 1");
        /* Wait jump (dev_native_gx.inc, np_step): census counts how many slices each
         * stepped wait spans; 1 also reads a GX/RAM poll once per slice step. */
        const char* jump_option=getenv("IVALICE_DEV_NATIVE_WAIT_JUMP");
        native_wait_jump=!jump_option || !*jump_option || !strcmp(jump_option,"0") || !strcmp(jump_option,"off")?0u:
            !strcmp(jump_option,"census")?1u:!strcmp(jump_option,"1")?2u:3u;
        require(native_wait_jump<3,"IVALICE_DEV_NATIVE_WAIT_JUMP must be off, census or 1");
        dev_geometry_set_native_wait(native_gxwait);native_poll_reset();
        if(native_gxwait || native_spi || native_rampoll)fprintf(stderr,"DEV_NATIVE_DEVICES gxwait=%s spi=%u rampoll=%u\n",
            gx_option && *gx_option?gx_option:"off",native_spi,native_rampoll);
        if(native_wait_jump)fprintf(stderr,"DEV_NATIVE_WAIT_JUMP requested=%s mode=%s\n",jump_option,native_wait_jump==2?"held":"census");
    }
    native_adpcm_init();
    native_scan_init();
    {
        const char* option=getenv("IVALICE_DEV_BLOCKS");
        blocks_enabled=option && (!strcmp(option,"1") || !strcmp(option,"fast") || !strcmp(option,"lean")) && p->cycle_scheduler && (p->blocks[0].count || p->blocks[1].count) &&
            (!dev_window_requested() || !strcmp(option,"fast") || !strcmp(option,"lean")) && !dev_perf_cpu_enabled && !p->memory_trace && !g_runtime_deep_trace;
        block_active=0;block_calls=block_continued=block_direct=0;memset(block_stops,0,sizeof(block_stops));
        if(blocks_enabled)block_prepare(p);
        if(option && *option)fprintf(stderr,"DEV_BLOCKS requested=%s active=%u rows=%u,%u\n",option,blocks_enabled,p->blocks[0].count,p->blocks[1].count);
    }
    {
        const char* option=getenv("IVALICE_DEV_NATIVE_CARD");const char* pages=getenv("IVALICE_DEV_CARD_PAGES");
        native_card_mode=!option || !*option?0u:!strcmp(option,"shadow")?1u:!strcmp(option,"1")?2u:
                         !strcmp(option,"ideal")?3u:!strcmp(option,"end")?4u:5u;
        require(native_card_mode<5,"IVALICE_DEV_NATIVE_CARD must be shadow, 1, end or ideal");
        card_page_log=pages && !strcmp(pages,"1");
        card_loop_entries = card_transfer_steps = card_words_read = card_transfer_ticks = card_matches =
            card_mismatches = card_checks_abandoned = 0;
        memset(card_fallbacks, 0, sizeof(card_fallbacks));
        card_clock_matches = card_clock_mismatches = card_clock_interruptions = card_instructions =
            card_short_steps = 0;
        memset(card_stop_reasons, 0, sizeof(card_stop_reasons));
        memset(card_device_limits, 0, sizeof(card_device_limits));
        memset(&nc_shadow,0,sizeof(nc_shadow));card_pages=0;card_page_digest=2166136261u;
        if(native_card_mode || card_page_log)fprintf(stderr,"DEV_NATIVE_CARD requested=%s pages=%u\n",option?option:"off",card_page_log);
    }
    {   /* Native slice scheduler (opt-in; see part 1). */
        const char* option=getenv("IVALICE_DEV_NATIVE_SLICE");
        require(dev_native_slice_parse(option,&slice_ticks),"native slice must be off or 1..65536 system ticks");
        require(!slice_ticks || p->cycle_scheduler,"native slice requires the cycle scheduler");
        slice_live=slice_skip_advance=0;slice_count=slice_turns=slice_skipped=0;memset(slice_ends,0,sizeof(slice_ends));
        {   const char* range=getenv("IVALICE_DEV_SLICE_TIME");uint32_t lo=0,hi=0;
            if(range && *range){char* end;lo=(uint32_t)strtoul(range,&end,16);if(*end=='-'){const char* h=end+1;hi=(uint32_t)strtoul(h,&end,16);if(end==h || *end)hi=0;}}
            slice_time_on=range && *range && hi && lo<=hi && slice_ticks;
            require(!range || !*range || slice_time_on,"IVALICE_DEV_SLICE_TIME must be LO-HI (hex) and needs IVALICE_DEV_NATIVE_SLICE");
            slice_time_lo=lo;slice_time_hi=hi;memset(slice_time_seconds,0,sizeof(slice_time_seconds));
            memset(slice_time_count,0,sizeof(slice_time_count));memset(slice_time_turns,0,sizeof(slice_time_turns));
        }
        const char* halt=getenv("IVALICE_DEV_NATIVE_SLICE_HALT");const char* yield=getenv("IVALICE_DEV_NATIVE_SLICE_YIELD");
        require(dev_native_slice_parse_halt(halt,&slice_halt_jump),"native slice halt must be off or jump");
        require(dev_native_slice_parse_yield(yield,&slice_yield_flags),"native slice yield must be off or ipc, spin or ipc,spin");
        require(slice_ticks || (!slice_halt_jump && !slice_yield_flags),"native slice sub-options require IVALICE_DEV_NATIVE_SLICE");
        require(dev_native_slice_parse_onoff(event_order_env("IVALICE_DEV_NATIVE_HALT7_SKIP"),&halt7_skip),"IVALICE_DEV_NATIVE_HALT7_SKIP must be off or 1");
        require(dev_native_slice_parse_onoff(event_order_env("IVALICE_DEV_NATIVE_CARD_LONG"),&card_long),"IVALICE_DEV_NATIVE_CARD_LONG must be off or 1");
        require(slice_ticks || (!halt7_skip && !card_long),"IVALICE_DEV_NATIVE_HALT7_SKIP / CARD_LONG require IVALICE_DEV_NATIVE_SLICE");
        require(!card_long || native_card_mode==2,"IVALICE_DEV_NATIVE_CARD_LONG requires IVALICE_DEV_NATIVE_CARD=1 (native exact)");
        memset(halt7_why,0,sizeof(halt7_why));halt7_catchups=halt7_catch_ticks=card_long_steps=card_long_ticks=0;
        if(halt7_skip || card_long)fprintf(stderr,"DEV_NATIVE_EVENT_ORDER requested halt7_skip=%u card_long=%u (schedule-changing)\n",halt7_skip,card_long);
        slice_pending_yield=slice_yielded=0;slice_writes=slice_halt_hops=slice_halt_hop_ticks=slice_halt_other_halted=0;
        memset(slice_halt_bound,0,sizeof(slice_halt_bound));memset(slice_halt_busy,0,sizeof(slice_halt_busy));
        if(option && *option)fprintf(stderr,"DEV_NATIVE_SLICE requested=%s active=%u ticks=%u halt_jump=%u yield=%u\n",option,slice_ticks!=0,slice_ticks,slice_halt_jump,slice_yield_flags);
    }
    {   /* Write generations (opt-in; independent of the slice switch; see part 1). */
        const char* option=getenv("IVALICE_DEV_NATIVE_GEN");
        require(dev_native_gen_parse(option,&gen_mode),"native generations must be off, 1 or check");
        gen_epoch=0;gen_hits=gen_misses=gen_fills=gen_skips=0;
        if(gen_mode){
            if(!gen_table)gen_table=(DevNativeGenTable*)malloc(sizeof(*gen_table));
            for(unsigned c=0;c<2;++c)if(!gen_cache[c])gen_cache[c]=(DevNativeGenEntry*)malloc(GEN_ENTRIES*sizeof(DevNativeGenEntry));
            require(gen_table && gen_cache[0] && gen_cache[1],"native generation table allocation");
            memset(gen_table,0,sizeof(*gen_table));
            for(unsigned c=0;c<2;++c)memset(gen_cache[c],0,GEN_ENTRIES*sizeof(DevNativeGenEntry));
        }
        if(option && *option)fprintf(stderr,"DEV_NATIVE_GEN requested=%s mode=%u\n",option,gen_mode);
    }
    {   /* Exact RAM fast path for loads and stores (opt-in; dev_bus_fast.inc). */
        const char* option=getenv("IVALICE_DEV_BUS_FAST");
        require(bus_fast_parse(option,&bus_fast_mode),"IVALICE_DEV_BUS_FAST must be off, 1 or check");
        if(p->memory_trace)bus_fast_mode=0; /* traces record every access in the full path */
        /* The translator's inline bus_* serve nothing themselves while every fast window
         * has no data, so they always end in bus_*_slow (read_bus/write_bus). Nothing in
         * this executable gives a window data; tight2 region code relies on it
         * (dev_region_lean.h), so it is checked here. */
        require(!g_busf_main.data && !g_busf_itcm.data && !g_busf_dtcm.data && !g_busf_wram_lo[0].data &&
            !g_busf_wram_lo[1].data && !g_busf_wram_hi[0].data && !g_busf_wram_hi[1].data,
            "translator bus fast windows must stay empty in the dev boot");
        /* Tight2 inline loads: only while the fast path serves (not cross-checking). */
        ivalice_bus_fast_v1.on=bus_fast_mode==1;
        ivalice_bus_fast_v1.reads=0;
        bus_fast_reads=bus_fast_writes=bus_fast_fills=bus_fast_slow_pages=bus_fast_checks=0;
        if(bus_fast_mode){memset(bus_fast_table,0,sizeof(bus_fast_table));bus_fast_flushes=0;}
        if(option && *option)fprintf(stderr,"DEV_BUS_FAST requested=%s active=%u\n",option,bus_fast_mode!=0);
    }
    rb_setup(p); /* region blocks and row counts (dev_region_blocks.inc); after the slice setup */
    {   /* Tight4 inline stores (dev_region_lean.h): the write note's state, as gen_note_write uses it. */
        typedef char gen_slots_match[DEV_NATIVE_GEN_SLOTS==IVALICE_STORE_GEN_SLOTS?1:-1];
        typedef char watch_slots_match[DEV_BLOCK_WATCH_SLOTS==IVALICE_STORE_WATCH_SLOTS && DEV_BLOCK_WATCH_SHIFT==IVALICE_STORE_WATCH_SHIFT?1:-1];
        (void)sizeof(gen_slots_match);(void)sizeof(watch_slots_match);
        IvaliceBusStore* S=&ivalice_bus_store_v1;
        S->gen_on=gen_mode!=0;S->gen=gen_mode?gen_table->gen:NULL;
        S->watch_on=rb_fast;S->marked=rb_fast?rb_watch->marked:NULL;S->writes=0;
        require(!S->gen_on || S->gen,"write generation table missing");require(!S->watch_on || S->marked,"region watch missing");
    }
    unsigned window_closed=0,window_poll=0,state_request=0;uint64_t presented_frame=0;
    uint64_t meter_at=0;
    const char* meter=getenv("IVALICE_DEV_PCM_METER_AT");
    if(meter && *meter){
        require(!dev_window_requested(),"PCM meter requires a headless run");
        char* end=NULL;errno=0;
        meter_at=strtoull(meter,&end,10);
        require(*meter>='0' && *meter<='9' && !*end && errno!=ERANGE && meter_at,"invalid PCM meter frame");
    }
    {
        const char* replay_path=getenv("IVALICE_DEV_INPUT_REPLAY");
        if(replay_path && *replay_path){
            FILE* replay_file=fopen(replay_path,"r");
            require(replay_file!=NULL,"development input replay unavailable");
            int valid=dev_input_replay_read(&input_replay,replay_file);fclose(replay_file);
            require(valid,"development input replay invalid");
            fprintf(stderr,"DEV_INPUT_REPLAY events=%u\n",input_replay.count);
        }
        const char* tail=getenv("IVALICE_DEV_REPLAY_TAIL_FRAMES");
        if(tail && *tail){
            char* end;unsigned long value=strtoul(tail,&end,10);
            require(*tail>='0' && *tail<='9' && !*end && value>0 && value<=3600 && input_replay.count,"invalid replay observation limit");
            replay_tail_frames=(unsigned)value;
        }
    }
    run_limits_setup();
    step_control=(unsigned)dev_step_initialize(input_replay.count?input_replay.events[input_replay.count-1].frame:0);
    ram_tools_init();
    snapshot_setup(); /* dev_snapshot.inc; nothing happens unless a snapshot switch is set */
    state_script_setup(); /* dev_snapshot.inc: IVALICE_DEV_STATE_SCRIPT (developer test of F5/F8) */
    unsigned observe_frames=step_control || meter_at || ram_tools;
    require(!step_control || (!dev_window_requested() && !replay_tail_frames),"interactive steps require headless mode without replay tail stop");
    uint64_t step_frame=0;
    dev_geometry_set_guest_ram(locate(0,0x02000000u,0x400000u,DEV_R)); /* read-only: where opening windows will stand; also for headless wide captures */
    if(dev_window_requested()){
        host_window=dev_window_create(dev_audio_output);require(host_window!=NULL,"local window adapter unavailable");
        dev_window_guest_ram(host_window,locate(0,0x02000000u,0x400000u,DEV_R)); /* read-only, presentation panels */
        dev_window_board_source(host_window,dev_video_dispatch_board);
        dev_window_page_under_help_source(host_window,dev_video_page_under_help);
        if(dev_video_render_scale()>1u)dev_window_scaled_source(host_window,dev_video_window_scaled,dev_video_render_scale());
        /* One message from the launcher at the start (play.py: a save recovered from a session that
         * did not close normally), shown like the save-state notices. Window only; the game never sees it. */
        const char* start_notice=getenv("IVALICE_DEV_START_NOTICE");
        if(start_notice && *start_notice && strlen(start_notice)<=240){
            dev_window_notice(host_window,start_notice);fputs("DEV_START_NOTICE shown\n",stderr);
        }
    }
    if(dev_input_replay_step(&input_replay,0))apply_development_input();
    const char* reuse_option=getenv("IVALICE_DEV_REUSE_NATIVE_CONTEXT");
    const int allow_reuse=reuse_option && !strcmp(reuse_option,"1");
    /* Only a completed cycle-scheduled native turn leaves an exact saved copy.
     * Keep its owner local to this run and forget it across host callbacks. */
    enum { NO_SAVED_CPU=2 };
    unsigned saved_cpu=NO_SAVED_CPU;
    fprof_setup(); /* IVALICE_DEV_FRAME_PROFILE only; after every counter reset */
    {   /* IVALICE_DEV_TIME_SAMPLE only (diagnostic sampler thread; nothing guest-visible). */
        const unsigned* const tags[2]={&active,&block_active};dev_time_sample_setup(tags,2,dev_video_frames);
    }
    if(snapshot_resume()){ /* dev_snapshot.inc: the run continues from the snapshot's frame */
        step_frame=presented_frame=dev_video_frames();saved_cpu=NO_SAVED_CPU;
    }
    while(!done[0] || !done[1]){
        if(!p->cycle_scheduler){for(unsigned c=0;c<2;++c)if(!done[c])run_one(c,0);}
        else{
            unsigned c;
            if(done[0])c=1;else if(done[1])c=0;
            else{uint64_t arm9=cycles[0]/2,arm7=cycles[1];c=arm9<arm7?0u:arm9>arm7?1u:(cycles[0]&1u)?1u:0u;
                if(c && halt7_skip)c=halt7_turn(); /* schedule-changing, opt-in */}
            unsigned path=slice_ticks?slice_run(c,saved_cpu==c):run_one(c,saved_cpu==c);
            saved_cpu=allow_reuse && path==DEV_CPU_PATH_NATIVE?c:NO_SAVED_CPU;
        }
        if(host_window){
            uint64_t frame=dev_video_frames();
            /* A native slice is ~100 instructions per loop turn: poll 16x as often
             * so the 4 ms input/audio pump cadence holds during slow frames. */
            if(!(++window_poll&(slice_ticks?63u:1023u)) || frame!=presented_frame){
                saved_cpu=NO_SAVED_CPU;
                if(!poll_window_input()){window_closed=1;break;}
                apply_development_input();
                {const unsigned request=dev_window_take_state_request(host_window);if(request)state_request=request;}
            }
            if(frame!=presented_frame){
                const uint32_t* upper=dev_video_presented_screen(0);const uint32_t* lower=dev_video_presented_screen(1);
                require(upper && lower,"completed display buffers unavailable");
                unsigned lower_width=256;const uint32_t* lower_wide=dev_video_window_wide(&lower_width);
                const DevUiGroup* ui_groups=NULL;const unsigned ui_count=dev_geometry_ui_groups(&ui_groups);
                dev_window_presented_frame(host_window,lower_wide && lower_width>256u?dev_video_presented_ui_mode():0,
                                          lower_wide && lower_width>256u?dev_video_shifted_dial():0);
                {unsigned floor_width=0;const uint32_t* floor=lower_wide && lower_width>256u?dev_video_roster_floor(&floor_width):NULL;
                 dev_window_roster_floor(host_window,floor,floor_width);}
                dev_window_area_panel(host_window,lower_wide && lower_width>256u?dev_video_area_panel_top():-1,dev_video_light(),dev_video_upper_light());
                {unsigned scene_width=0,scene_height=0;const uint32_t* scene=dev_video_two_screen_scene(&scene_width,&scene_height);
                 dev_window_scene(host_window,scene,scene_width,scene_height);}
                if(!dev_window_present_wide(host_window,upper,lower,lower_wide?lower_wide:lower,lower_wide?lower_width:256u,
                                            ui_groups?&ui_groups[0].x0:NULL,ui_count,frame)){window_closed=1;break;}
                /* Widescreen battle HUD: move the HUD pieces only while the viewer shows the wide battle. */
                /* A dialogue-only extension over black must not open the next scene's geometry gate. */
                dev_geometry_set_ui_shift(dev_window_wide_hud(host_window) && dev_video_wide_effect_visible() &&
                                          dev_geometry_width()>256u?(dev_geometry_width()-256u)/2u:0u);
                /* v0.4.3 B + rework: the 16:9 picture without the game's windows a Unit Info card replaces. */
                dev_geometry_set_presented_ui(dev_geometry_width()>256u?dev_window_presented_ui(host_window):0);
                dev_geometry_set_full_pictures(dev_window_full_pictures(host_window));
                {int help[4]={0,0,0,0};
                 if(dev_geometry_width()<=256u || !dev_window_wants_page_under_help(host_window,help))help[2]=0;
                 dev_geometry_set_page_under_help(help[0],help[1],help[2],help[3]);}
                dev_geometry_set_scene_view(dev_window_shows_scenes(host_window));
                presented_frame=frame;
                tell_of_unwritten_save();
                /* Player save state (F5/F8, dev_snapshot.inc): at the first turn boundary after a
                 * frame completes, like the developer snapshots. A load shows its frame next. */
                if(state_request){player_state(state_request);if(state_request==2)presented_frame=~(uint64_t)0;state_request=0;saved_cpu=NO_SAVED_CPU;}
            }
        }
        if(rb_frame_log)rb_frame_log_step(); /* IVALICE_DEV_FRAME_LOG diagnostic only */
        if(dev_input_replay_step(&input_replay,dev_video_frames())){
            saved_cpu=NO_SAVED_CPU;
            apply_development_input();
        }
        if(observe_frames && dev_video_frames()!=step_frame){
            saved_cpu=NO_SAVED_CPU;
            step_frame=dev_video_frames();
            if(ram_tools)ram_tools_frame(step_frame);
            if(meter_at && step_frame>=meter_at){
                if(step_frame==meter_at){
                    DevAudioLevels m=dev_audio_read_levels();
                    fprintf(stderr,"DEV_PCM_METER frame=%llu produced=%llu stereo_frames=%u nonzero_l=%u nonzero_r=%u peak_l=%u peak_r=%u changes=%u\n",
                        (unsigned long long)step_frame,(unsigned long long)dev_audio_frames(),m.frames,
                        m.nonzero[0],m.nonzero[1],m.peak[0],m.peak[1],m.changes);
                }else fprintf(stderr,"DEV_PCM_METER_MISSED requested=%llu observed=%llu\n",
                    (unsigned long long)meter_at,(unsigned long long)step_frame);
                meter_at=0;observe_frames=step_control || ram_tools;
            }
            if(step_control){
                uint32_t before=step_buttons;
                uint8_t pen_before=step_touch.down;
                int keep_running=dev_step_frame(step_frame,&step_buttons,&step_touch);
                if(step_buttons!=before || step_touch.down!=pen_before)apply_development_input();
                if(!keep_running)break;
            }
        }
        if(snap_frame_next<snap_frame_count && dev_video_frames()>=snap_frames[snap_frame_next]){
            saved_cpu=NO_SAVED_CPU;snapshot_take(); /* dev_snapshot.inc; between two turns, changes nothing */
        }
        if(state_script_step())saved_cpu=NO_SAVED_CPU; /* IVALICE_DEV_STATE_SCRIPT only */
        require(!dev_input_replay_observed(&input_replay,dev_video_frames(),replay_tail_frames),"input replay observation limit");
    }
    block_report();native_card_report();slice_report();gen_report();rb_report();bus_fast_report();
    misaligned_h_report();
    report->window_closed=window_closed;
    native_search_tp_report();
    native_mi_report();native_adpcm_report();native_scan_report();
    if(window_closed){
        fprintf(stderr,"DEV_WINDOW_CLOSED instructions=%llu host_changes=%llu guest_pressed_reads=%llu\n",steps,window_changes,window_pressed_reads);
        dev_video_capture_checkpoint_if_requested();
    }
    memcpy(report->cpu,contexts,sizeof(contexts));report->instructions=steps;report->thumb_instructions=thumb_steps;
    report->calls=calls;report->mmio_writes=mmio_writes;
    report->geometry_stall_ticks=geometry_stall_ticks;
    report->card_transfers=card.transfers;report->card_words=card.words;report->card_rom_words=card.rom_words;report->card_serial_bytes=card.serial_bytes;
    report->dma_units[0]=dma.units[0];report->dma_units[1]=dma.units[1];
    memcpy(report->irq_entries,irq_entries,sizeof(irq_entries));memcpy(report->irq_returns,irq_returns,sizeof(irq_returns));
    memcpy(report->halt_entries,halt_entries,sizeof(halt_entries));memcpy(report->halt_wakes,halt_wakes,sizeof(halt_wakes));memcpy(report->halt_ticks,halt_ticks,sizeof(halt_ticks));
    report->cpu_instructions[0]=g_insn_count[0];report->cpu_instructions[1]=g_insn_count[1];
}
