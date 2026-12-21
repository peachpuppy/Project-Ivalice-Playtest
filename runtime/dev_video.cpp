#include "dev_video.h"
#include "dev_geometry.h"
#include "dev_perf.h"
#include "dev_frame_profile.h"
#include "gpu2d.h"
#include "gpu3d.h"
#include "vram.h"
#include "dev_snapshot.h"
#include "dev_effect_bg.hpp"
#include "dev_scaled_composite.hpp"
#include "host_profile.h"
#include "emu_profile.h"
extern "C" {
#include "frame_bmp.h"
#include "dev_raster.h"
}
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <vector>
#include <chrono>
#include <cstdlib>
#include <string>
#include <algorithm>
#include <limits>
static uint16_t power,display3d;
static uint64_t system_ticks,completed_frames,next_video_edge;
static void (*hblank_callback)(void);
void dev_video_set_hblank_callback(void (*callback)(void)){hblank_callback=callback;}
static void (*vblank_callback)(void);
void dev_video_set_vblank_callback(void (*callback)(void)){vblank_callback=callback;}
static uint16_t render_xpos;
static bool captured_visible,captured_checkpoint;
static uint64_t sample_frames[8];
static unsigned sample_count,sample_next;
static std::string sample_directory;
static void configure_frame_samples();
static void capture_sample_frame();
static void capture_visible_if_requested();
static bool render_scale_check();
static std::string frame_directory(const char* variable); // reads one environment value (getenv_s on Windows)
static std::chrono::steady_clock::time_point started;
static double wall_seconds=5.0;
int dev_set_wall_seconds(unsigned seconds){if(seconds>7200)return 0;wall_seconds=seconds?seconds:5;return 1;}
void dev_set_wall_unlimited(){wall_seconds=std::numeric_limits<double>::infinity();}
double dev_wall_seconds(){return wall_seconds;}
double dev_elapsed_seconds(){return std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();}
void dev_video_exclude_host_pause(uint64_t nanoseconds){
    if(nanoseconds>static_cast<uint64_t>(INT64_MAX))dev_fail("host pause duration overflow");
    started+=std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::nanoseconds(static_cast<int64_t>(nanoseconds)));
}
uint16_t nds_powercontrol9(){return power;}
// Another title's adaptive-compositor switch (asked only by the widened presenter): never this game.
bool nds_title_patches_mph_adaptive_centered_native(){return false;}
// The 2D scanline worker registers itself for the pinned host profiler, which
// this runtime does not use; registration is a no-op here.
void nds_hostprof_register_current_thread(NdsHostProfRole){}
void nds_hostprof_unregister_current_thread(){}
namespace nds_emu_detail {
NdsEmuProfile g_profile{};bool g_sampling=false,g_enabled=false;uint8_t g_cur=NDS_EMU_NONE;
uint64_t g_last=0,g_bus_gate=0,g_bus_modulus=0,g_modulus=0,g_round_counter=0;
}
namespace nds_dispatch_timing_detail {
uint64_t g_overhead_ticks=0;
uint64_t tick_now_slow(){dev_fail("profiling unsupported");}
}
// Widescreen prototype: the whole wide 3D line of each scanline, copied when
// the 2D engine fetches the line (so it belongs to the frame being composed).
// Two frames' worth, by frame parity; presentation only.
static std::vector<uint32_t> wide3d[2];
static unsigned wide3d_width=256;
static dev_wide_effect::SpellLight spell_light;
static dev_wide_effect::LightRow light_rows[2][192];
static bool effect_frame[2]{},effect_trace=false,track_effect=false;
// ws6: the guest's master brightness (engine A, MASTER_BRIGHT) sampled mid-frame, so the
// wide side strips fade with the guest picture (fades into a battle).
static uint16_t frame_master[2]{};
static uint32_t frame_regs[2][3]{}; // DISPCNT, BLDCNT|BLDALPHA<<16, BLDY shadow (BLDY is write-only)
static uint8_t bldy_shadow;          // last EVY the guest wrote to engine A's BLDY (0x04000054)
static unsigned long long checked_light_frames,checked_light_rows,light_pixels_different;
static void verify_effect_light();
// Backdrop widening (IVALICE_DEV_WIDE_BACKDROP): the wide attribute lines and
// the stretched pieces' polygon IDs of the same frame, for the composition gate.
static std::vector<uint32_t> wide3d_attr[2];
static uint64_t wide3d_backdrop[2][2];static uint32_t wide3d_clear_id[2];static unsigned wide3d_world[2],wide3d_cards[2];
static int wide3d_presented[2]; // v0.4.3: the presentation the frame's 16:9 rows were rendered for (dev_geometry_presented_mode)
static int wide3d_dial[2]; // follows the same completed picture, not the next geometry request
static uint64_t completed_frames_for_wide();
const uint32_t* nds_gpu3d_line(int y){
    if(dev_geometry_enabled()){
        if(wide3d_width>256u && y>=0 && y<192){
            std::vector<uint32_t>& frame=wide3d[completed_frames_for_wide()&1u];
            if(frame.size()==static_cast<size_t>(wide3d_width)*192u)
                std::memcpy(frame.data()+static_cast<size_t>(y)*wide3d_width,dev_geometry_wide_line(y),wide3d_width*sizeof(uint32_t));
            if(!y){wide3d_world[completed_frames_for_wide()&1u]=dev_geometry_wide_scene();wide3d_cards[completed_frames_for_wide()&1u]=dev_geometry_stage_cards();
                   wide3d_presented[completed_frames_for_wide()&1u]=dev_geometry_presented_mode();
                   wide3d_dial[completed_frames_for_wide()&1u]=dev_geometry_shifted_dial();}
            const unsigned slot=static_cast<unsigned>(completed_frames_for_wide()&1u);
            std::vector<uint32_t>& attr=wide3d_attr[slot];
            if(attr.size()==static_cast<size_t>(wide3d_width)*192u){
                if(!y)dev_geometry_backdrop_ids(&wide3d_backdrop[slot][0],&wide3d_backdrop[slot][1],&wide3d_clear_id[slot]);
                const uint32_t* line=dev_geometry_wide_attributes(y);
                if(line)std::memcpy(attr.data()+static_cast<size_t>(y)*wide3d_width,line,wide3d_width*sizeof(uint32_t));
                else std::memset(attr.data()+static_cast<size_t>(y)*wide3d_width,0,wide3d_width*sizeof(uint32_t));
            }
        }
        return dev_geometry_line(y);
    }
    if((nds_gpu2d_read(0x04000000,4)&0x30108u)==0x10108u)dev_fail("3D layer unsupported");
    return nullptr;
}
const uint32_t* nds_gpu3d_capture_line(int y){if(dev_geometry_enabled())return dev_geometry_line(y);dev_fail("3D capture unsupported");}
const uint32_t* nds_gpu3d_wide_line(int y){
    if(dev_geometry_enabled() && dev_geometry_width()>256u)return dev_geometry_wide_line(y);
    dev_fail("wide 3D unsupported");
}
// Only read for the skybox repair, which this title does not enable.
const uint32_t* nds_gpu3d_wide_attr_line(int){return nullptr;}
uint16_t nds_gpu3d_output_width(){return static_cast<uint16_t>(dev_geometry_enabled()?dev_geometry_width():256u);}
// Deferred 3D rows (IVALICE_DEV_3D_ROWS, staged 2D renderer; dev_geometry.h).
uint32_t nds_gpu3d_line_defer(int y){return dev_geometry_enabled()?dev_geometry_line_defer(y):0u;}
void nds_gpu3d_line_fetch(int y,uint32_t token,uint32_t* out){dev_geometry_line_fetch(y,token,out);}
bool nds_gpu3d_display_readback_latency(){return false;}
bool nds_gpu3d_projection_has_perspective(){return dev_geometry_perspective()!=0;}
void nds_gpu3d_set_render_xpos(uint16_t v){render_xpos=v;if(dev_geometry_enabled())dev_geometry_xpos(v);}
uint16_t nds_gpu3d_render_xpos(){return dev_geometry_enabled()?dev_geometry_get_xpos():render_xpos;}
uint32_t nds_gpu3d_render_polygon_count(){return dev_geometry_polygons();}
static std::string frame_directory(const char* variable);
static void wide_gate_reset();
static void wide_gate_update();
static bool video_wide_gate_enabled();
/* IVALICE_DEV_WIDE=1 (or an even width 258..448; 1 = 342, i.e. 16:9 at 192 lines):
 * presentation-only widescreen prototype. The 3D engine renders a wider field
 * of view at the native pixel scale; the guest still sees the middle 256 pixels,
 * and the host presents the 2D engine's adaptive (widened) composite. */
static unsigned video_wide_width(){
    const std::string text=frame_directory("IVALICE_DEV_WIDE");
    if(text.empty() || text=="0")return 256u;
    if(text=="1")return 342u;
    unsigned value=0;
    for(char c:text){if(c<'0' || c>'9')dev_fail("IVALICE_DEV_WIDE must be 1 or an even width 258..448");value=value*10u+static_cast<unsigned>(c-'0');if(value>448u)break;}
    if(value<258u || value>448u || (value&1u))dev_fail("IVALICE_DEV_WIDE must be 1 or an even width 258..448");
    return value;
}
/* IVALICE_DEV_2D_WORKERS=1..4 (default 1; slow frames 2, docs/DEV_LOG_SLOW_FRAMES_2_20261126.md):
 * scanline worker threads of the 2D renderer. Each line's registers are latched at submit and
 * rendered from that copy, guest VRAM/palette/OAM/VRAMCNT accesses and frame end fence the
 * pool, and staged capture writes are applied in line order on this thread, so the number of
 * workers changes only which host thread draws a line, not the pixels. */
static bool video_wide_gate_enabled(){
    static const bool enabled=[]{
        const std::string text=frame_directory("IVALICE_DEV_WIDE_GATE");
        if(!text.empty() && text!="0" && text!="1")dev_fail("IVALICE_DEV_WIDE_GATE must be 0 or 1");
        return text!="0";
    }();
    return enabled;
}
static unsigned video_2d_workers(){
    const std::string text=frame_directory("IVALICE_DEV_2D_WORKERS");
    if(text.empty())return 1u;
    if(text.size()!=1 || text[0]<'1' || text[0]>'4')dev_fail("IVALICE_DEV_2D_WORKERS must be 1 to 4");
    return static_cast<unsigned>(text[0]-'0');
}
/* IVALICE_DEV_2D_LATE=1 (speed-965, docs/DEV_LOG_SPEED_965_20261127.md; default off): the staged
 * 2D renderer (tools/prepare_dev_video_source.py) no longer drains its line jobs at line 192.
 * There it only makes sure every queued line has its deferred 3D row (the next 3D frame starts
 * right after and overwrites the rows); the lines keep rendering into the back buffer they
 * latched and are drained at the next fence: a guest VRAM/palette/OAM/VRAMCNT access, a
 * present/capture of the frame, a full ring or line 0. A staged display-capture write keeps the
 * drain at 192. Only which host thread draws a line, and when, changes. */
bool nds_gpu2d_dev_late_drain(){
    static const bool late=[]{const std::string text=frame_directory("IVALICE_DEV_2D_LATE");
        if(text.empty() || text=="0")return false;
        if(text!="1")dev_fail("IVALICE_DEV_2D_LATE must be 0 or 1");
        return true;}();
    return late;
}
/* IVALICE_DEV_2D_STATS=1 (speed-965, diagnostic only): the 2D pool's counters at shutdown. */
void nds_gpu2d_dev_late_stats(uint64_t* frames,uint64_t* fallbacks,uint64_t* rows);
static void video_2d_stats(){
    if(frame_directory("IVALICE_DEV_2D_STATS")!="1")return;
    NdsGpu2dProfile p{};nds_gpu2d_profile(&p);
    uint64_t late_frames=0,late_fallbacks=0,late_rows=0;nds_gpu2d_dev_late_stats(&late_frames,&late_fallbacks,&late_rows);
    unsigned long long waits=0,wait_ns=0;dev_geometry_rows_wait(&waits,&wait_ns);
    std::fprintf(stderr,"DEV_2D_STATS workers=%u threaded=%llu inline=%llu helped=%llu fence_wait_ms=%.1f render_ms=%.1f scanlines=%llu captures=%llu late_frames=%llu late_fallbacks=%llu late_fence_rows=%llu row_waits=%llu row_wait_ms=%.1f drains",
        video_2d_workers(),static_cast<unsigned long long>(p.threaded_lines),static_cast<unsigned long long>(p.inline_lines),
        static_cast<unsigned long long>(p.fence_helped_lines),static_cast<double>(p.fence_wait_ns)/1e6,static_cast<double>(p.render_ns)/1e6,
        static_cast<unsigned long long>(p.scanlines),static_cast<unsigned long long>(p.staged_captures),
        static_cast<unsigned long long>(late_frames),static_cast<unsigned long long>(late_fallbacks),static_cast<unsigned long long>(late_rows),
        waits,static_cast<double>(wait_ns)/1e6);
    for(uint32_t i=0;i<NDS_GPU2D_FENCE_CAUSE_COUNT;++i)
        std::fprintf(stderr," %s=%llu/%llu",nds_gpu2d_fence_cause_name(i),static_cast<unsigned long long>(p.fence_drains[i]),static_cast<unsigned long long>(p.fenced_lines[i]));
    std::fprintf(stderr,"\n");
}
void dev_video_reset(){
    hblank_callback=nullptr;
    vblank_callback=nullptr;
    dev_perf_reset();
    started=std::chrono::steady_clock::now();
    next_video_edge=0;system_ticks=completed_frames=0;render_xpos=0;captured_visible=captured_checkpoint=false;
    configure_frame_samples();
    effect_frame[0]=effect_frame[1]=false; spell_light={};
    track_effect=frame_directory("IVALICE_DEV_WIDE_EFFECTS")=="1";
    effect_trace=track_effect && frame_directory("IVALICE_DEV_EFFECT_TRACE")=="1";
    checked_light_frames=checked_light_rows=light_pixels_different=0;
    // One 2D scanline worker. The pinned renderer latches each line's registers
    // at submit and fences guest VRAM/palette/OAM/VRAMCNT accesses and frame end.
    power=display3d=0;nds_gpu2d_set_threaded(true,video_2d_workers());nds_gpu2d_set_adaptive_workers(0);
    nds_gpu2d_set_direct_present(false);
    // A deferred row must not be fetched from a 3D device that is being replaced.
    if(dev_geometry_rows_deferred())nds_gpu2d_drain(NDS_GPU2D_FENCE_FRAME);
    nds_vram_reset();dev_geometry_reset();
    if(const unsigned wide=video_wide_width();wide>256u){
        if(!dev_geometry_enabled())dev_fail("IVALICE_DEV_WIDE needs the software 3D build");
        dev_geometry_set_width(wide);
        std::fprintf(stderr,"DEV_VIDEO_WIDE width=%u\n",dev_geometry_width());
        wide3d_width=dev_geometry_width();wide_gate_reset();
        for(auto& frame:wide3d)frame.assign(static_cast<size_t>(wide3d_width)*192u,0u);
        for(auto& frame:wide3d_attr)frame.clear();
        if(dev_geometry_backdrop_enabled())for(auto& frame:wide3d_attr)frame.assign(static_cast<size_t>(wide3d_width)*192u,0u);
    }else wide3d_width=256u;
    nds_gpu2d_reset();nds_gpu2d_start_frame();
}
void dev_video_time(uint64_t ticks){
    if(ticks<=system_ticks)return;
    if(ticks<next_video_edge){
        dev_geometry_time(ticks*2);
        system_ticks=ticks;
        return;
    }
    const uint64_t last=ticks/2130u;
    for(uint64_t line=system_ticks/2130u;line<=last;++line){
        if(!(line&255u) && dev_elapsed_seconds()>=dev_wall_seconds())dev_fail("wall time limit");
        const uint64_t start=line*2130u;const unsigned y=static_cast<unsigned>(line%263u);
        if(start>system_ticks && start<=ticks){
            dev_geometry_time(start*2);
            if(!y){dev_geometry_frame();nds_gpu2d_start_frame();
                // v0.4: also the intro shaft (a widened whole-screen layer) with its BG3 flash;
                // LightRow::supported() still requires the same light layout.
                effect_frame[completed_frames&1u]=track_effect && (dev_geometry_wide_effect_active()!=0 || dev_geometry_screen_layer_active()!=0 ||
                    dev_wide_effect::LightRow::layout_now());
                if(effect_trace && effect_frame[completed_frames&1u]!=effect_frame[(completed_frames+1u)&1u])
                    std::fprintf(stderr,"DEV_EFFECT_BOUNDARY next_frame=%llu active=%d\n",
                        static_cast<unsigned long long>(completed_frames+1u),effect_frame[completed_frames&1u]);
                if(effect_frame[completed_frames&1u])spell_light.frame();}
            if(y==144 || y==215)dev_geometry_raster(y);
            if(y==192){uint64_t begin=dev_perf_clock();const DevFprofMark mark=dev_fprof_enter();nds_gpu2d_vblank();nds_gpu2d_finish_frame();dev_fprof_leave(DEV_FPROF_RENDER2D,mark);dev_perf_add(DEV_PERF_2D,begin);++completed_frames;if(effect_trace && effect_frame[(completed_frames-1u)&1u])verify_effect_light();
                if(wide3d_width>256u && video_wide_gate_enabled())wide_gate_update();capture_visible_if_requested();
                if(sample_next<sample_count && completed_frames==sample_frames[sample_next])capture_sample_frame();
                if(vblank_callback)vblank_callback();
                if(render_scale_check())dev_geometry_scaled_check();
                dev_geometry_raster(192);dev_perf_frame(completed_frames);}
        }
        // Match the selected renderer's scanline latch point, before status HBlank.
        if(y<192 && start<=UINT64_MAX-1584u && start+1584u>system_ticks && start+1584u<=ticks)
            {dev_geometry_time((start+1584u)*2);uint64_t begin=dev_perf_clock();const DevFprofMark mark=dev_fprof_enter();if(effect_frame[completed_frames&1u])
                light_rows[completed_frames&1u][y].capture(spell_light,wide3d_width,effect_trace);
                // Diagnostic (IVALICE_DEV_EFFECT_TRACE): where the light layer's BG3 bitmap lies on one row.
                if(effect_trace && (y==20u || y==96u || y==170u) && light_rows[completed_frames&1u][y].valid){const auto& lr=light_rows[completed_frames&1u][y];
                    int lo=-1,hi=-1;for(unsigned c=0;c<wide3d_width;++c)if(lr.color[c]&0x8000u){if(lo<0)lo=static_cast<int>(c);hi=static_cast<int>(c);}
                    std::fprintf(stderr,"DEV_EFFECT_ROW frame=%llu y=%u ref=%d,%d pa=%d pc=%d bg=%04x alpha=%04x drawn=%d..%d\n",static_cast<unsigned long long>(completed_frames+1u),y,
                        lr.ref_x,lr.ref_y,lr.pa,lr.pc,lr.bg,lr.alpha,lo,hi);}
            if(y==96u){const unsigned fs=completed_frames&1u;frame_master[fs]=static_cast<uint16_t>(nds_gpu2d_read(0x0400006c,2));
                frame_regs[fs][0]=nds_gpu2d_read(0x04000000,4);frame_regs[fs][1]=nds_gpu2d_read(0x04000050,4);frame_regs[fs][2]=bldy_shadow;}
            nds_gpu2d_render_scanline(static_cast<int>(y));dev_fprof_leave(DEV_FPROF_RENDER2D,mark);dev_perf_add(DEV_PERF_2D,begin);}
        if(hblank_callback && y<192 && start<=UINT64_MAX-DEV_ARM9_HBLANK_TICK){
            const uint64_t edge=start+DEV_ARM9_HBLANK_TICK;
            if(system_ticks<edge && edge<=ticks)hblank_callback();
        }
    }
    // Watchdog lines must still check wall time on every advancing call.
    next_video_edge=0;
    if(last&255u){
        const unsigned phase=static_cast<unsigned>(ticks%2130u);
        unsigned edge=2130u;
        if(last%263u<192u){
            if(phase<1584u)edge=1584u;
            else if(phase<DEV_ARM9_HBLANK_TICK)edge=DEV_ARM9_HBLANK_TICK;
        }
        const unsigned delta=edge-phase;
        next_video_edge=ticks>UINT64_MAX-delta?UINT64_MAX:ticks+delta;
    }
    dev_geometry_time(ticks*2);system_ticks=ticks;
}
uint64_t dev_video_frames(){return completed_frames;}
void dev_video_dump_vram(const char* dir,unsigned long long frame){
    if(!dir)return;
    for(int engine=0;engine<2;++engine){
        struct Part {const char* name;uint32_t size;int kind;};
        const Part parts[]={{"bg",engine?0x20000u:0x80000u,0},{"obj",engine?0x20000u:0x40000u,1},{"pal",0x400u,2},{"oam",0x400u,3}};
        for(const Part& part:parts){
            char path[1024];std::snprintf(path,sizeof(path),"%s/vram-%llu-%d-%s.bin",dir,frame,engine,part.name);
            FILE* out=nullptr;
#ifdef _WIN32
            if(fopen_s(&out,path,"wb"))out=nullptr;
#else
            out=std::fopen(path,"wb");
#endif
            if(!out)continue;
            std::vector<uint8_t> buf(part.size,0);
            if(part.kind==0)for(uint32_t a=0;a<part.size;++a)buf[a]=static_cast<uint8_t>(nds_vram_read_bg(engine,a,1));
            else if(part.kind==1)for(uint32_t a=0;a<part.size;++a)buf[a]=static_cast<uint8_t>(nds_vram_read_obj(engine,a,1));
            else{const uint8_t* src=part.kind==2?nds_vram_renderer_palette(engine):nds_vram_renderer_oam(engine);if(src)std::memcpy(buf.data(),src,part.size);}
            std::fwrite(buf.data(),1,buf.size(),out);std::fclose(out);
        }
    }
    std::fprintf(stderr,"DEV_VRAM_DUMP frame=%llu dir=%s\n",frame,dir);
}
const uint32_t* dev_video_presented_screen(unsigned screen){return screen<2 && completed_frames?nds_gpu2d_framebuffer(static_cast<int>(screen)):nullptr;}
static uint64_t completed_frames_for_wide(){return completed_frames;}
static uint64_t wide_reason[NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT],wide_own_frames;
static std::vector<uint32_t> wide_own;
/* Composition gate (IVALICE_DEV_WIDE; IVALICE_DEV_WIDE_GATE=0 turns it off for
 * comparison). The game frames its shots for 256 pixels: its cameras stop at
 * the map's own edge, and portraits, dialogue boxes and banners (3D quads in
 * this game) sit against the old screen edges. When a side strip would show
 * the empty space past the map's edge, the widened frame looks cut off on that
 * side. So the wide frame is shown only while BOTH strips are covered by
 * drawn geometry; otherwise the guest's full 4:3 picture is shown (the viewer
 * centres it). The verdict changes at once on a scene boundary (a dark/faded
 * frame); between boundaries 4:3 becomes 16:9 after the strips stay covered
 * for wide_gate_hold frames, and 16:9 stays (cutscene-wide-gate, integrated
 * with that change). Presentation
 * only: nothing the guest sees or computes changes. */
static int wide_gate=-1;                 // -1 off/unknown, 0 = show 4:3, 1 = show wide
static unsigned wide_gate_streak,wide_cover[2];
static uint64_t wide_gate_frame,wide_gate_narrow_frames,wide_gate_switches;
static constexpr unsigned wide_gate_hold=30,wide_gate_cover_pct=85;
static bool video_wide_gate_enabled();
int dev_video_wide_effect_visible(){return wide_gate==1 || !video_wide_gate_enabled();}
static bool stage_on=false,stage_opened=false;
static void wide_gate_reset(){stage_on=stage_opened=false;wide_gate=-1;wide_gate_streak=0;wide_gate_frame=0;wide_gate_narrow_frames=wide_gate_switches=0;}
static void wide_gate_update(){
    if(wide_gate_frame==completed_frames)return; // once per completed frame (window and captures both ask)
    wide_gate_frame=completed_frames;
    const unsigned slot=static_cast<unsigned>((completed_frames-1u)&1u);
    const std::vector<uint32_t>& frame3d=wide3d[slot];
    const unsigned extra=(wide3d_width-256u)/2u;
    unsigned covered[2]{};
    // ws6 (2026-11-28): strip pixels drawn by the widened backdrop
    // (IVALICE_DEV_WIDE_BACKDROP) now count as covered: the game's own
    // backdrop past the map edge is a finished picture, so a battle scene is
    // shown 16:9 from its first frame (story intro included) instead of 4:3
    // until the camera finds terrain on both sides (Larva Den: jump mid-first-
    // Move, frame ~10705). Without the backdrop switch nothing changes.
    auto drawn=[&](size_t i){
        const uint32_t c=frame3d[i];
        return (c>>24) && (c&0x3f3f3fu); // drawn geometry: opaque and not the (black) clear colour
    };
    for(unsigned y=0;y<192u;++y){
        const size_t row=static_cast<size_t>(y)*wide3d_width;
        for(unsigned x=0;x<extra;++x){
            covered[0]+=drawn(row+x);
            covered[1]+=drawn(row+wide3d_width-1u-x);
        }
    }
    const unsigned strip=extra*192u;
    wide_cover[0]=covered[0]*100u/strip;wide_cover[1]=covered[1]*100u/strip;
    // ws6: only a scene with battle terrain widens (the area map is made of screen
    // cards that cover the strips too, but its 4:3 frame is part of the picture).
    // Scene boundary: the guest's lower screen is (nearly) black, e.g. a fade.
    const uint32_t* native=nds_gpu2d_framebuffer(1);unsigned dark=0,samples=0;
    for(unsigned i=0;i<256u*192u;i+=7u,++samples)dark+=(native[i]&0xe0e0e0u)==0u;
    const bool boundary=dark*100u>=samples*97u;
    // v0.4 "black stage": a dialogue box or banner (screen card >= 64 px)
    // and a mostly black screen (New Game opening, "There's the bell.", 966-75
    // frames 4287-4809). Its sides are black in 16:9 as in 4:3, so it may show
    // 16:9 with the box at the new edge (no jump when the classroom appears).
    // It never decides at a scene boundary (a fade frame with a card would keep the next,
    // possibly 4:3-composed, scene wide: the title on 966-77); once the scene is visible it
    // opens 16:9 at once (no hold), so the box does not jump after half a second.
    // (Hidden terrain may already be loaded behind the black, 966-76 dump 4700, so what is
    // visible decides: nothing drawn in the strips.)
    // Once shown 16:9 the dialogue box sits in a strip (966-77: right strip 12-29% drawn),
    // so a black stage that is already wide stays while it is still black with a card.
    const bool black_stage=wide3d_cards[slot]>0 && dark*100u>=samples*60u &&
                           (wide_cover[0]+wide_cover[1]<=10u || (stage_on && wide_gate==1));
    stage_on=black_stage;
    const int verdict=wide3d_world[slot]>0 && wide_cover[0]>=wide_gate_cover_pct && wide_cover[1]>=wide_gate_cover_pct;
    // A black stage's 16:9 is not sticky: when the screen stops being one (the title
    // brightening after its fade, 966-78 frames 857-1229) it is 4:3 again at once.
    if(wide_gate<0 || boundary){if(wide_gate>=0 && wide_gate!=verdict)++wide_gate_switches;wide_gate=verdict;wide_gate_streak=0;stage_opened=false;}
    else if(black_stage && !wide_gate){wide_gate=1;wide_gate_streak=0;++wide_gate_switches;stage_opened=true;}
    else if(stage_opened && wide_gate==1 && !black_stage && !verdict){wide_gate=0;wide_gate_streak=0;++wide_gate_switches;stage_opened=false;}
    // Sticky (integration, pass 4): between scene boundaries the picture only
    // widens (once the strips have been covered for wide_gate_hold frames) and
    // never narrows again, so a battle does not flip between 4:3 and 16:9 (and
    // the HUD between layouts) when the camera nears a map edge.
    else if(verdict && !wide_gate){if(++wide_gate_streak>=wide_gate_hold){wide_gate=1;wide_gate_streak=0;++wide_gate_switches;stage_opened=false;}}
    else if(verdict && stage_opened)stage_opened=false; // terrain now justifies 16:9 on its own
    else wide_gate_streak=0;
    if(!wide_gate)++wide_gate_narrow_frames;
    // Diagnostic (IVALICE_DEV_WIDE_HUD_HEADLESS=1, headless review captures only): move
    // edge cards and the area-map frame whenever the gate shows 16:9, as the window
    // does on its wide pages (the window's own page rules, e.g. the merchant layout,
    // are not applied). Presentation only; unset = no change.
    static const bool hud_headless=frame_directory("IVALICE_DEV_WIDE_HUD_HEADLESS")=="1";
    if(hud_headless)dev_geometry_set_ui_shift(wide_gate==1?(wide3d_width-256u)/2u:0u);
    static const bool reg_trace=frame_directory("IVALICE_DEV_WIDE_REG_TRACE")=="1";
    if(reg_trace)std::fprintf(stderr,"DEV_WIDE_REGS frame=%llu dispcnt=%08x bld=%08x bldy=%04x master=%04x dark=%u\n",static_cast<unsigned long long>(completed_frames),
        frame_regs[slot][0],frame_regs[slot][1],frame_regs[slot][2],frame_master[slot],dark*100u/samples);
    static int logged=-2;
    if(wide_gate!=logged){logged=wide_gate;std::fprintf(stderr,"DEV_VIDEO_WIDE_GATE_SWITCH frame=%llu gate=%d cover_left=%u%% cover_right=%u%% boundary=%d\n",
        static_cast<unsigned long long>(completed_frames),wide_gate,wide_cover[0],wide_cover[1],boundary?1:0);}
}
// DS master brightness on an 0x00RRGGBB pixel: mode 1 towards white, 2 towards
// black, factor 0..16 (GBATEK MASTER_BRIGHT). Applied to the wide side strips only;
// the guest's middle 256 columns already have it.
static uint32_t master_bright(uint32_t rgb,uint16_t master){
    const unsigned mode=(master>>14)&3u,f=std::min(master&31u,16u);
    if(!f || (mode!=1u && mode!=2u))return rgb;
    uint32_t out=0;
    for(unsigned k=0;k<3u;++k){
        const unsigned c=(rgb>>(8u*k))&255u;
        out|=(mode==2u?c-c*f/16u:c+(255u-c)*f/16u)<<(8u*k);
    }
    return out;
}
// DS brightness blend (BLDCNT mode 2 up / 3 down, EVY 0..16) on a side-strip
// pixel when the 3D layer (BG0) is a first target: the fade into a battle uses
// it on all layers (Larva Den 6630-6820: BLDCNT 0x00ff), so the guest's middle
// went black while the strips stayed lit (961-78). Presentation only.
static uint32_t blend_bright(uint32_t rgb,uint32_t bldcnt,uint32_t evy){
    const unsigned mode=(bldcnt>>6)&3u,f=std::min(evy&31u,16u);
    if(!(bldcnt&1u) || f==0u || mode<2u)return rgb;
    return master_bright(rgb,static_cast<uint16_t>((mode==2u?1u:2u)<<14|f));
}
// 3D colour (6-bit R,G,B in bytes 0..2, 5-bit alpha in byte 3) -> 0x00RRGGBB.
static uint32_t rgb_from_3d(uint32_t c){
    const uint32_t r=c&63u,g=(c>>8)&63u,b=(c>>16)&63u;
    return ((r<<2|r>>4)<<16)|((g<<2|g>>4)<<8)|(b<<2|b>>4);
}
// Diagnostic only. Validate the separate BG3 reconstruction against every
// guest-composited centre pixel, even on frames for which no image is saved.
static void verify_effect_light(){
    const unsigned slot=(completed_frames-1u)&1u, margin=(wide3d_width-256u)/2u;
    const auto& raw=wide3d[slot];
    const uint32_t* native=nds_gpu2d_framebuffer(1);
    unsigned different=0,rows=0;
    for(unsigned y=0;y<192;++y){
        const auto& light=light_rows[slot][y];
        if(!light.valid)continue;
        ++rows;
        for(unsigned x=0;x<256;++x){
            const unsigned col=x+margin;
            const uint32_t predicted=rgb_from_3d(light.combine(raw[y*wide3d_width+col],col));
            different+=predicted!=(native[y*256u+x]&0xffffffu);
        }
    }
    ++checked_light_frames;checked_light_rows+=rows;light_pixels_different+=different;
    if(different || rows<192)std::fprintf(stderr,"DEV_EFFECT_VERIFY frame=%llu valid_rows=%u differing_pixels=%u\n",
        static_cast<unsigned long long>(completed_frames),rows,different);
}
int dev_video_presented_ui_mode(void){return completed_frames?wide3d_presented[(completed_frames-1u)&1u]:0;}
int dev_video_shifted_dial(void){return completed_frames?wide3d_dial[(completed_frames-1u)&1u]:0;}
const uint32_t* dev_video_presented_wide(unsigned screen,unsigned* width){
    if(width)*width=256u;
    if(screen>=2 || !completed_frames)return nullptr;
    if(!dev_geometry_enabled() || wide3d_width<=256u)return nds_gpu2d_framebuffer(static_cast<int>(screen));
    if(screen==1u && video_wide_gate_enabled()){
        wide_gate_update();
        if(!wide_gate)return nds_gpu2d_framebuffer(1); // the full 4:3 shot (width 256)
    }
    NdsGpu2dProfile before{},after{};nds_gpu2d_profile(&before);
    uint16_t w=256;const uint32_t* pixels=nds_gpu2d_adaptive_framebuffer(static_cast<int>(screen),&w);
    nds_gpu2d_profile(&after);
    unsigned reason=NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT;
    for(unsigned i=0;i<NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT;++i)
        if(after.adaptive_fallback_frames[i]!=before.adaptive_fallback_frames[i]){reason=i;++wide_reason[i];}
    if(width)*width=w;
    if(reason==NDS_GPU2D_ADAPTIVE_ENGINE_B)return pixels;
    if(width)*width=wide3d_width;
    // Always the runtime's own wide frame on the 3D engine's screen (pass 4):
    // the toolchain's widened frames stretch 2D text layers into the right
    // strip. Own frame: the native composite in the middle, the wide 3D layer
    // in the side strips (the battle HUD is 3D cards, moved by
    // dev_geometry_set_ui_shift), and the composite's own edge colour where
    // the 3D layer is empty. Unit Info uses its separate render across
    // the whole width, including the centre (see write_center).
    const uint32_t* native=nds_gpu2d_framebuffer(static_cast<int>(screen));
    const std::vector<uint32_t>& frame3d=wide3d[(completed_frames-1u)&1u];
    const unsigned extra=(wide3d_width-256u)/2u;
    wide_own.resize(static_cast<size_t>(wide3d_width)*192u);
    for(unsigned y=0;y<192u;++y){
        const uint32_t* src=native+static_cast<size_t>(y)*256u;
        const uint32_t* line3d=frame3d.data()+static_cast<size_t>(y)*wide3d_width;
        uint32_t* dst=wide_own.data()+static_cast<size_t>(y)*wide3d_width;
        const unsigned slot=(completed_frames-1u)&1u;
        const auto side_rgb=[&](uint32_t c,unsigned col){
            return master_bright(blend_bright(rgb_from_3d(effect_frame[slot]?light_rows[slot][y].combine(c,col):c),frame_regs[slot][1],frame_regs[slot][2]),frame_master[slot]);
        };
        for(unsigned x=0;x<extra;++x){
            const uint32_t l=line3d[x],r=line3d[wide3d_width-1u-x];
            dst[x]=(l>>24)?side_rgb(l,x):src[0];
            dst[wide3d_width-1u-x]=(r>>24)?side_rgb(r,wide3d_width-1u-x):src[255];
        }
        scaled_composite::write_center(dst,src,line3d,extra,screen==1u && wide3d_presented[slot]!=0,side_rgb);
    }
    ++wide_own_frames;
    return wide_own.data();
}
// Internal render scale (IVALICE_DEV_RENDER_SCALE=1..4, default 1 = off; presentation only,
// runtime/dev_render_scale.hpp). IVALICE_DEV_RENDER_SCALE_CHECK=1 also draws every frame through
// the tile path at scale 1 and compares it with the game's own 3D picture (self-test).
unsigned dev_video_render_scale(){
    static const unsigned scale=[]{const std::string text=frame_directory("IVALICE_DEV_RENDER_SCALE");const char* v=text.c_str();
        if(!*v)return 1u;
        if(v[1] || v[0]<'1' || v[0]>'4')dev_fail("IVALICE_DEV_RENDER_SCALE must be 1, 2, 3 or 4");
        return static_cast<unsigned>(v[0]-'0');}();
    return scale;
}
static bool render_scale_check(){
    static const bool on=frame_directory("IVALICE_DEV_RENDER_SCALE_CHECK")=="1";
    return on;
}
static std::vector<uint32_t> scaled_own;
static unsigned long long scaled_frames,scaled_refused_frames,scaled_px_3d,scaled_px_all;
static uint64_t fine_live_samples, fine_raster_ns, fine_compose_ns;
static uint64_t fine_clock_ns(){
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
// Diagnostic for captures: which presented pixels used the scaled 3D render (mask), why the others did not.
static std::vector<uint32_t> scaled_mask;static unsigned scaled_no_alpha,scaled_mismatch,scaled_samples;
// What the presented picture shows for a 3D-layer colour at wide column `col` of row `y` when no
// 2D layer covers it: the same conversion, light layer, BLDY fade and master brightness the wide
// side strips use (dev_video_presented_wide).
static uint32_t present_3d(uint32_t c,unsigned col,unsigned y,unsigned slot){
    return master_bright(blend_bright(rgb_from_3d(effect_frame[slot]?light_rows[slot][y].combine(c,col):c),frame_regs[slot][1],frame_regs[slot][2]),frame_master[slot]);
}
// Called right after a frame is complete (line 192, before the VBlank swap), like the capture and
// the viewer's present. Each presented pixel that equals the 3D layer's own colour there (no 2D
// layer on top, no blend) is replaced by the N x N pixels of the sharper 3D render; every other
// pixel (2D text and panels, blends) is enlarged with nearest neighbour.
static const uint32_t* presented_scaled(const uint32_t* presented,unsigned w1,
                                        unsigned* width,unsigned* height,bool capture_diagnostics){
    const unsigned n=dev_video_render_scale();
    if(n<2u || !completed_frames)return nullptr;
    if(!presented || w1<256u || w1>448u)return nullptr;
    const unsigned rw=dev_geometry_enabled()?dev_geometry_width():256u;
    static const bool measure=[]{
        const char* value=std::getenv("IVALICE_DEV_FINE_TIMING");
        return value && !std::strcmp(value,"1");
    }();
    const bool timed=measure && !capture_diagnostics;
    const uint64_t raster_start=timed?fine_clock_ns():0;
    unsigned hw=0,hh=0,refused=0;
    const uint32_t* hi=(dev_geometry_enabled() && w1<=rw)?dev_geometry_scaled_frame(n,&hw,&hh,&refused):nullptr;
    const uint64_t compose_start=timed?fine_clock_ns():0;
    if(!hi)++scaled_refused_frames;
    // Windows can draw the original frame directly when the scene cannot use
    // the fine renderer. Diagnostic captures still emit the enlarged fallback.
    if(!hi && !capture_diagnostics)return nullptr;
    const unsigned off=hi?(rw-w1)/2u:0u,ow=w1*n,slot=static_cast<unsigned>((completed_frames-1u)&1u);
    scaled_own.resize(static_cast<size_t>(ow)*192u*n);
    if(capture_diagnostics){
        scaled_mask.resize(static_cast<size_t>(w1)*192u);
        scaled_no_alpha=scaled_mismatch=scaled_samples=0;
    }
    for(unsigned y=0;y<192u;++y){
        const uint32_t* line3d=hi?dev_geometry_wide_line(static_cast<int>(y)):nullptr;
        for(unsigned x=0;x<w1;++x){
            const uint32_t c=presented[static_cast<size_t>(y)*w1+x]&0xffffffu; // the 2D composite sets the top byte; compare colour only
            const unsigned col=x+off;
            const bool pure=line3d && (line3d[col]>>24) && present_3d(line3d[col],col,y,slot)==c;
            scaled_px_3d+=pure;++scaled_px_all;
            if(capture_diagnostics){
                const bool has_geometry=line3d && (line3d[col]>>24);
                scaled_mask[static_cast<size_t>(y)*w1+x]=pure?0xffffffu:has_geometry?0x800000u:0x000080u;
                if(line3d && !has_geometry)++scaled_no_alpha;
                if(has_geometry && !pure){
                    ++scaled_mismatch;
                    if(scaled_samples<6 && !(x%37) && !(y%23)){
                        ++scaled_samples;
                        std::fprintf(stderr,"DEV_RENDER_SCALE_MISMATCH x=%u y=%u presented=%06x expected=%06x raw3d=%08x\n",
                                     x,y,c,present_3d(line3d[col],col,y,slot),line3d[col]);
                    }
                }
            }
            auto* dst=scaled_own.data()+static_cast<size_t>(y)*n*ow+x*n;
            const auto* src=pure?hi+static_cast<size_t>(y)*n*hw+col*n:nullptr;
            scaled_composite::write_block(dst,ow,n,c,src,hw,[&](uint32_t pixel){
                return present_3d(pixel,col,y,slot);
            });
        }
    }
    ++scaled_frames;
    if(timed){
        ++fine_live_samples;
        fine_raster_ns+=compose_start-raster_start;
        fine_compose_ns+=fine_clock_ns()-compose_start;
    }
    if(width)*width=ow;
    if(height)*height=192u*n;
    return scaled_own.data();
}
const uint32_t* dev_video_presented_scaled(const uint32_t* native,unsigned native_width,unsigned* width,unsigned* height){
    return presented_scaled(native,native_width,width,height,false);
}
void dev_video_shutdown(){
    if(fine_live_samples)
        std::fprintf(stderr,"DEV_FINE_TIMING live=%llu raster_ms_per_frame=%.3f compose_ms_per_frame=%.3f\n",
            static_cast<unsigned long long>(fine_live_samples),
            static_cast<double>(fine_raster_ns)/(1e6*fine_live_samples),
            static_cast<double>(fine_compose_ns)/(1e6*fine_live_samples));
    if(dev_video_render_scale()>1u || render_scale_check()){
        dev_geometry_scaled_report();
        std::fprintf(stderr,"DEV_RENDER_SCALE_PRESENT scale=%u frames=%llu refused=%llu pixels_3d=%llu pixels=%llu\n",
            dev_video_render_scale(),scaled_frames,scaled_refused_frames,scaled_px_3d,scaled_px_all);
    }
    if(effect_trace)std::fprintf(stderr,"DEV_EFFECT_VERIFY_TOTAL frames=%llu rows=%llu differing_pixels=%llu\n",
        checked_light_frames,checked_light_rows,light_pixels_different);
    if(wide3d_width>256u){
        std::fprintf(stderr,"DEV_VIDEO_WIDE_PRESENT own=%llu",static_cast<unsigned long long>(wide_own_frames));
        for(unsigned i=0;i<NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT;++i)if(wide_reason[i])
            std::fprintf(stderr," %s=%llu",nds_gpu2d_adaptive_fallback_name(i),static_cast<unsigned long long>(wide_reason[i]));
        std::fprintf(stderr,"\n");
        if(wide_gate>=0)std::fprintf(stderr,"DEV_VIDEO_WIDE_GATE shown_4x3=%llu switches=%llu\n",
            static_cast<unsigned long long>(wide_gate_narrow_frames),static_cast<unsigned long long>(wide_gate_switches));
    }
    dev_geometry_backdrop_report();
    dev_perf_stop();video_2d_stats();nds_gpu2d_shutdown_workers();dev_geometry_shutdown();
}
static bool video_memory(uint32_t a){return a>=0x05000000u && a<0x08000000u;}
static bool bank_register(uint32_t a){return a>=0x04000240u && a<0x0400024cu;}
static bool engine_register(uint32_t a){return (a>=0x04000000u && a<0x04000070u) || (a>=0x04001000u && a<0x04001070u);}
// Engine B has no separate DISPSTAT/VCOUNT, 3D control, capture or FIFO.
// Its unused holes read zero and ignore writes in this development profile.
static bool engine_b_unused(uint32_t a){return (a>=0x04001004u && a<0x04001008u) || (a>=0x04001058u && a<0x0400106cu);}
int dev_video_address(unsigned cpu,uint32_t a){
    return dev_geometry_address(cpu,a) || (cpu<2 && (video_memory(a) || (!cpu && (engine_register(a) || bank_register(a) || (a>=0x04000304u && a<0x04000308u))) || (cpu==1 && a==0x04000240u)));
}
static void access(unsigned cpu,uint32_t a,unsigned n){
    if(!dev_video_address(cpu,a) || (n!=1 && n!=2 && n!=4) || (a&(n-1u)))dev_fail("invalid video access");
}
static int bank_index(uint32_t a){unsigned off=a-0x04000240u;return off<7?static_cast<int>(off):off==8?7:off==9?8:-1;}
void dev_video_write(unsigned cpu,uint32_t a,uint32_t v,unsigned n){
    access(cpu,a,n);
    if(dev_geometry_address(cpu,a)){dev_geometry_write(a,v,n);return;}
    if(video_memory(a)){if(uint64_t(a)+n>0x08000000u)dev_fail("invalid video access");nds_video_write(cpu?7:9,a,v,n);return;}
    if(cpu)dev_fail("ARM7 video register write unavailable");
    if(engine_b_unused(a))return;
    if(a>=0x04000304u && a<0x04000308u){
        unsigned shift=(a&3u)*8u;uint32_t mask=(n==4?UINT32_MAX:(1u<<(8*n))-1u)<<shift;
        power=static_cast<uint16_t>(((power&~mask)|((v<<shift)&mask))&0x820fu);dev_geometry_power(power);return;
    }
    if(bank_register(a)){
        if(uint64_t(a)+n>0x0400024cu)dev_fail("invalid VRAM register access");
        for(unsigned i=0;i<n;++i){if(a+i==0x04000247u)dev_fail("WRAMCNT requires runtime ownership");
            int bank=bank_index(a+i);if(bank>=0)nds_vram_map(static_cast<unsigned>(bank),static_cast<uint8_t>(v>>(8*i)));}
        return;
    }
    const uint32_t off=a&0xfffu;
    if(off>=4 && off<8)dev_fail("raster register requires runtime ownership");
    if(off>=0x60 && off<0x64){
        // DISP3DCNT configuration is independent of submitting/rendering3D.
        // Bits12/13 acknowledge error flags; no geometry has been accepted,
        // so both error sources remain clear. Bit15 and upper half are unused.
        const unsigned shift=(off&3u)*8u;
        const uint32_t mask=(n==4?UINT32_MAX:(1u<<(8*n))-1u)<<shift;
        display3d=static_cast<uint16_t>(((display3d&~mask)|((v<<shift)&mask))&0x4fffu);return;
    }
    if(off>=0x68 && off<0x6c)dev_fail("main-memory display FIFO unsupported");
    if(track_effect && (power&2u) && a>=0x04000030u && a<0x04000040u)spell_light.write(a,v,n);
    if(a<=0x04000054u && a+n>0x04000054u)bldy_shadow=static_cast<uint8_t>((v>>(8u*(0x04000054u-a)))&31u); // presentation shadow only
    nds_gpu2d_write(a,v,n);
    const uint32_t control=nds_gpu2d_read(a&~0xfffu,4);
    if(!dev_geometry_enabled() && (control&0x30108u)==0x10108u && !(a&0x1000u))dev_fail("3D layer unsupported");
    if(!(a&0x1000u) && ((control>>16)&3u)==3u)dev_fail("main-memory display unsupported");
    if(!dev_geometry_enabled() && (off>=0x64 && off<0x68) && (nds_gpu2d_read(0x04000064,4)&0x81000000u)==0x81000000u)
        dev_fail("3D capture unsupported");
}
uint32_t dev_video_read(unsigned cpu,uint32_t a,unsigned n){
    // Kept for standalone clock checks; native DISPSTAT/VCOUNT use dev_raster.
    if(a==0x04000006 && n==2)return static_cast<uint32_t>((system_ticks/2130u)%263u);
    access(cpu,a,n);
    if(dev_geometry_address(cpu,a))return dev_geometry_read(a,n);
    if(video_memory(a))return nds_video_read(cpu?7:9,a,n);
    if(cpu==1 && a==0x04000240)return nds_vramstat();
    if(engine_b_unused(a))return 0;
    if(a>=0x04000304u && a<0x04000308u)return (power>>((a&3u)*8u))&(n==4?UINT32_MAX:(1u<<(8*n))-1u);
    if(bank_register(a)){
        uint32_t value=0;for(unsigned i=0;i<n;++i){if(a+i==0x04000247u)dev_fail("WRAMCNT requires runtime ownership");
            int bank=bank_index(a+i);if(bank>=0)value|=uint32_t{nds_vramcnt(static_cast<unsigned>(bank))}<<(8*i);}
        return value;
    }
    if((a&0xfffu)>=4 && (a&0xfffu)<8)dev_fail("raster register requires runtime ownership");
    if((a&0xfffu)>=0x60 && (a&0xfffu)<0x64)
        return (static_cast<uint32_t>(display3d)>>((a&3u)*8u))&(n==4?UINT32_MAX:(1u<<(8*n))-1u);
    if((a&0xfffu)>=0x68 && (a&0xfffu)<0x6c)dev_fail("main-memory display FIFO unsupported");
    return nds_gpu2d_read(a,n);
}
static void save_framebuffer(const char* directory,bool diagnostics=true);
static std::string frame_directory(const char* variable){
#ifdef _WIN32
    size_t size=0;if(getenv_s(&size,nullptr,0,variable) || !size || size>32768)return {};
    std::vector<char> bytes(size);if(getenv_s(&size,bytes.data(),bytes.size(),variable))return {};
    return bytes.data();
#else
    const char* value=std::getenv(variable);return value?value:"";
#endif
}
static void configure_frame_samples(){
    sample_count=sample_next=0;sample_directory.clear();
    const std::string text=frame_directory("IVALICE_DEV_CAPTURE_FRAMES");
    if(text.empty())return;
    sample_directory=frame_directory("IVALICE_DEV_CAPTURE_FRAME_DIR");
    if(sample_directory.empty())dev_fail("frame sample directory required");
    size_t offset=0;
    while(offset<text.size()){
        if(sample_count==8 || text[offset]<'0' || text[offset]>'9')dev_fail("invalid frame samples");
        uint64_t frame=0;
        do{
            const unsigned digit=static_cast<unsigned>(text[offset]-'0');
            if(frame>(UINT64_MAX-digit)/10u)dev_fail("invalid frame samples");
            frame=frame*10u+digit;++offset;
        }while(offset<text.size() && text[offset]>='0' && text[offset]<='9');
        if(!frame)dev_fail("invalid frame samples");
        sample_frames[sample_count++]=frame;
        if(offset<text.size() && (text[offset++]!=',' || offset==text.size()))dev_fail("invalid frame samples");
    }
    // At most eight values; avoid GCC's small-array std::sort bounds warning.
    for(unsigned i=1;i<sample_count;++i){
        const uint64_t frame=sample_frames[i];unsigned j=i;
        while(j && sample_frames[j-1]>frame){sample_frames[j]=sample_frames[j-1];--j;}
        sample_frames[j]=frame;
    }
    for(unsigned i=1;i<sample_count;++i)if(sample_frames[i]==sample_frames[i-1])dev_fail("duplicate frame sample");
    if(!std::filesystem::create_directory(sample_directory))dev_fail("frame sample output must be fresh");
}
static void capture_sample_frame(){
    ++sample_next; // Do not retry file output during failure diagnostics.
    const auto out=std::filesystem::path(sample_directory)/("frame-"+std::to_string(completed_frames));
    dev_video_capture_presented(out.string().c_str());
    std::fprintf(stderr,"DEV_SAMPLE_FRAME_CAPTURED frame=%llu\n",static_cast<unsigned long long>(completed_frames));
}
void dev_video_capture_checkpoint_if_requested(){
    dev_perf_stop(); // Exclude checkpoint file output from final host-work sample.
    if(captured_checkpoint || !completed_frames)return;
    const std::string directory=frame_directory("IVALICE_DEV_CHECKPOINT_FRAME_DIR");if(directory.empty())return;
    captured_checkpoint=true; // Prevent recursion if diagnostic file output fails.
    dev_video_capture_presented(directory.c_str());
    std::fprintf(stderr,"DEV_CHECKPOINT_FRAME_CAPTURED frame=%llu\n",static_cast<unsigned long long>(completed_frames));
}
static void capture_visible_if_requested(){
    if(captured_visible || !(power&1u))return;
    const std::string directory=frame_directory("IVALICE_DEV_FRAME_DIR");if(directory.empty())return;
    bool varied=false;
    for(unsigned screen=0;screen<2 && !varied;++screen){const uint32_t* pixels=nds_gpu2d_framebuffer(static_cast<int>(screen));
        for(unsigned i=1;i<256u*192u;++i)if(pixels[i]!=pixels[0]){varied=true;break;}}
    if(!varied)return;
    dev_video_capture_presented(directory.c_str());captured_visible=true;
    std::fprintf(stderr,"DEV_VISIBLE_FRAME_CAPTURED frame=%llu\n",static_cast<unsigned long long>(completed_frames));
}

// Developer snapshots (dev_snapshot.h): the video clock and the registers this adapter keeps.
// VRAM/palette/OAM and both 2D engines are stored by dev_snapshot_video.cpp (the pinned
// renderer's own savestate export/import). Presentation-only widescreen/effect state is not
// stored: the next frames rebuild it.
void dev_video_snapshot(DevSnap* snap){
    DEV_SNAP(snap,power);DEV_SNAP(snap,display3d);DEV_SNAP(snap,system_ticks);DEV_SNAP(snap,completed_frames);
    DEV_SNAP(snap,next_video_edge);DEV_SNAP(snap,render_xpos);DEV_SNAP(snap,captured_visible);
    DEV_SNAP(snap,frame_master);DEV_SNAP(snap,frame_regs);DEV_SNAP(snap,bldy_shadow);DEV_SNAP(snap,effect_frame);
}
// After a load: frame samples at or before the restored frame are skipped; the restored frame
// itself is written if it is one (from the restored front buffer).
// The reserved v2 header word is checksummed but outside the machine layout.
// Old files contain zero. Keep the two stage flags and pending hold with the
// width so a rewind cannot inherit the scene we just left.
static constexpr uint32_t display_tag=0x57470100u;
static_assert(wide_gate_hold<=32);
uint32_t dev_video_snapshot_display(){
    if(wide3d_width<=256u || !video_wide_gate_enabled() || wide_gate<0)return 0;
    return display_tag | unsigned(wide_gate) | (unsigned(stage_on)<<1) |
        (unsigned(stage_opened)<<2) | (wide_gate_streak<<3);
}
void dev_video_snapshot_loaded(uint32_t display){
    if(wide3d_width>256u && video_wide_gate_enabled()){
        const unsigned streak=(display>>3)&31u;
        const bool known=(display&0xffffff00u)==display_tag && streak<wide_gate_hold;
        wide_gate=known?int(display&1u):-1;
        wide_gate_streak=known?streak:0;
        stage_on=known && (display&2u);
        stage_opened=known && (display&4u);
        // The side buffers still belong to the previous scene. Wait for a
        // fresh frame before measuring them, including for legacy snapshots.
        wide_gate_frame=completed_frames;
        std::fprintf(stderr,"DEV_VIDEO_GATE_RESTORED frame=%llu gate=%d streak=%u\n",
            static_cast<unsigned long long>(completed_frames),wide_gate,wide_gate_streak);
    }
    while(sample_next<sample_count && sample_frames[sample_next]<completed_frames)++sample_next;
    if(sample_next<sample_count && sample_frames[sample_next]==completed_frames)capture_sample_frame();
}
void dev_video_capture_presented(const char* directory){if(!completed_frames)dev_fail("no completed video frame");save_framebuffer(directory);}
void dev_video_capture_step_pair(const char* directory){
    if(!completed_frames)dev_fail("no completed video frame");
    save_framebuffer(directory,false);
}
void dev_video_capture(const char* directory){
    nds_gpu2d_start_frame();nds_gpu2d_render_frame();nds_gpu2d_vblank();nds_gpu2d_finish_frame();
    save_framebuffer(directory);
}
static void save_bmp(const std::filesystem::path& path,const uint32_t* pixels,unsigned width,unsigned height=192u){
    std::vector<uint8_t> rgba(static_cast<size_t>(width)*height*4u);
    for(size_t i=0;i<static_cast<size_t>(width)*height;++i){rgba[4*i]=static_cast<uint8_t>(pixels[i]>>16);rgba[4*i+1]=static_cast<uint8_t>(pixels[i]>>8);rgba[4*i+2]=static_cast<uint8_t>(pixels[i]);rgba[4*i+3]=255;}
    FrameRgba8 f{rgba.data(),rgba.size(),width,height,width*4u};auto size=frame_bmp_size(&f);
    if(size.status!=FRAME_BMP_OK)dev_fail("BMP size");
    std::vector<uint8_t> encoded(size.size);
    if(frame_bmp_encode(&f,encoded.data(),encoded.size()).status!=FRAME_BMP_OK)dev_fail("BMP encode");
    FILE* file=nullptr;
#ifdef _WIN32
    if(_wfopen_s(&file,path.c_str(),L"wb")!=0)file=nullptr;
#else
    file=std::fopen(path.c_str(),"wb");
#endif
    if(!file)dev_fail("BMP open");
    auto written=std::fwrite(encoded.data(),1,encoded.size(),file);auto closed=std::fclose(file);
    if(written!=encoded.size() || closed)dev_fail("BMP write");
}
static void save_framebuffer(const char* directory,bool diagnostics){
    std::filesystem::path out(directory);
    if(!std::filesystem::create_directory(out))dev_fail("capture output must be fresh");
    for(int screen=0;screen<2;++screen)save_bmp(out/(screen?"bottom.bmp":"top.bmp"),nds_gpu2d_framebuffer(screen),256u);
    // The interactive controller recycles exactly these two files in each slot.
    if(!diagnostics)return;
    // Widescreen prototype: also the presented wide lower screen (diagnostic; the
    // guest's own 256-pixel screens above are unchanged).
    if(wide3d_width>256u && completed_frames){
        unsigned width=256u;const uint32_t* wide=dev_video_presented_wide(1u,&width);
        if(wide && width>256u)save_bmp(out/"wide.bmp",wide,width);
        const unsigned slot=(completed_frames-1u)&1u;
        if(effect_frame[slot] && effect_trace){
            const auto& original=wide3d[slot];
            std::vector<uint32_t> raw(original.size()), expected(original.size());
            for(unsigned y=0;y<192;++y){
                const auto& r=light_rows[slot][y];
                for(unsigned x=0;x<wide3d_width;++x){
                    const unsigned i=y*wide3d_width+x;
                    raw[i]=rgb_from_3d(original[i]);
                    expected[i]=rgb_from_3d(r.combine(original[i],x));
                }
                if(!y)std::fprintf(stderr,"DEV_EFFECT_ROW frame=%llu display=%08x blend=%04x alpha=%04x bg3=%04x master=%04x ref=%d/%d pa=%d pc=%d supported=%d\n",static_cast<unsigned long long>(completed_frames),r.display,r.blend,r.alpha,r.bg,r.master,r.ref_x,r.ref_y,r.pa,r.pc,r.supported());
            }
            save_bmp(out/"effect-raw.bmp",raw.data(),wide3d_width);
            save_bmp(out/"effect-predicted.bmp",expected.data(),wide3d_width);
        }
        std::fprintf(stderr,"DEV_VIDEO_WIDE_FRAME frame=%llu presented=%u gate=%d cover_left=%u%% cover_right=%u%%\n",
            static_cast<unsigned long long>(completed_frames),width,wide_gate,wide_cover[0],wide_cover[1]);
    }
    if(frame_directory("IVALICE_DEV_SPRITE_DUMP")=="1")dev_geometry_sprite_dump((out/"sprites.txt").string().c_str());
    // Internal render scale: the presented lower screen at scale (scaled.bmp).
    if(dev_video_render_scale()>1u && completed_frames){
        unsigned width=0,height=0,native_width=256;
        const uint32_t* native=dev_video_presented_wide(1u,&native_width);
        const uint32_t* scaled=presented_scaled(native,native_width,&width,&height,true);
        if(scaled)save_bmp(out/"scaled.bmp",scaled,width,height);
        if(scaled && !scaled_mask.empty())save_bmp(out/"scaled-mask.bmp",scaled_mask.data(),width/dev_video_render_scale());
        std::fprintf(stderr,"DEV_RENDER_SCALE_PIXELS no_3d=%u not_equal=%u\n",scaled_no_alpha,scaled_mismatch);
        std::fprintf(stderr,"DEV_RENDER_SCALE_FRAME frame=%llu scale=%u size=%ux%u\n",
            static_cast<unsigned long long>(completed_frames),dev_video_render_scale(),width,height);
    }
}
