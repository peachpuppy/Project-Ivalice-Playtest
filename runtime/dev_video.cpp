#include "dev_video.h"
#include "dev_video_resume.hpp"
#include "dev_job_resume.hpp"
#include "dev_sort_resume.hpp"
#include "dev_optimize_resume.hpp"
#include "dev_fitting_resume.hpp"
#include "dev_dispatch_resume.hpp"
#include "dev_bazaar_resume.hpp"
#include "dev_territory_resume.hpp"
#include "dev_shop_resume.hpp"
#include "dev_geometry_resume.hpp"
#include "dev_geometry.h"
#include "dev_perf.h"
#include "dev_frame_profile.h"
#include "gpu2d.h"
#include "gpu3d.h"
#include "vram.h"
#include "dev_snapshot.h"
#include "dev_effect_bg.hpp"
#include "dev_scaled_composite.hpp"
#include "dev_story_edge.hpp"
#include "dev_wide_gate.hpp"
#include "dev_title_wide.hpp"
#include "dev_full_over.hpp"
#include "dev_scene_room.hpp"
#include "dev_roster_floor.hpp"
#include "dev_two_screen_scene.hpp"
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
static video_resume::Sides restored_sides;
static uint64_t restored_frame = 0;
static uint64_t window_picture_frame = 0;
static dev_wide_effect::SpellLight spell_light;
static dev_wide_effect::LightRow light_rows[2][192];
static bool effect_frame[2]{},effect_trace=false,track_effect=false;
// ws6: the guest's master brightness (engine A, MASTER_BRIGHT) sampled mid-frame, so the
// wide side strips fade with the guest picture (fades into a battle).
static uint16_t frame_master[2]{};
static uint32_t frame_regs[2][3]{}; // DISPCNT, BLDCNT|BLDALPHA<<16, BLDY shadow (BLDY is write-only)
static uint8_t bldy_shadow;          // last EVY the guest wrote to engine A's BLDY (0x04000054)
static uint8_t bldy_shadow_b;        // the same for engine B; not in the snapshots: the next write brings it back
static int upper_light[2]{16,16};    // dev_video_upper_light of the last two pictures
static int upper_light_now();
// A summon over both DS screens (dev_two_screen_scene.hpp).
static two_screen_scene::Registers scene_registers; // of the picture being drawn
static two_screen_scene::Picture scene_picture;
static bool is_scene_picture; // the finished picture belongs to one
static bool scene_shown;      // and somebody looks at it in 16:9
static void read_scene_registers();
static void finish_scene_picture();
static bool is_scene_checked();
static unsigned long long checked_light_frames,checked_light_rows,light_pixels_different;
static void verify_effect_light();
// Backdrop widening (IVALICE_DEV_WIDE_BACKDROP): the wide attribute lines and
// the stretched pieces' polygon IDs of the same frame, for the composition gate.
static std::vector<uint32_t> wide3d_attr[2];
static uint64_t wide3d_backdrop[2][2];static uint32_t wide3d_clear_id[2];static unsigned wide3d_world[2],wide3d_cards[2];
static scene_room::Room wide3d_room[2]; // and the room for a taller panel it was drawn with
static roster_floor::Pieces wide3d_floor[2]; // and the roster's own floor in it
static int wide3d_presented[2]; // v0.4.3: the presentation the frame's 16:9 rows were rendered for (dev_geometry_presented_mode)
static std::vector<uint32_t> own3d[2]; // the DS picture's own 3D rows, kept only for a full picture (dev_full_over.hpp)
static std::vector<uint32_t> page_under_help_rows[2]; // empty without an open Help box (dev_page_under_help.hpp)
static int wide3d_dial[2]; // follows the same completed picture, not the next geometry request
static int wide3d_panel[2]={-1,-1}; // likewise: the area map's location panel (dev_geometry_area_panel_top)
static bool wide3d_moved[2]; // groups already shifted in this render, before the next VBlank
static uint64_t completed_frames_for_wide();
// Diagnostic (IVALICE_DEV_WIDE_2D_AUDIT=1): one line for each full-width picture whose DS picture shows something the
// 3D rows do not explain, i.e. a layer of the 2D side that a picture made of 3D rows would lack (audit_2d_picture).
static bool audit_2d(){static const bool on=[]{const char* v=std::getenv("IVALICE_DEV_WIDE_2D_AUDIT");return v && v[0]=='1' && !v[1];}();return on;}
const uint32_t* nds_gpu3d_line(int y){
    if(dev_geometry_enabled()){
        if(wide3d_width>256u && y>=0 && y<192){
            std::vector<uint32_t>& frame=wide3d[completed_frames_for_wide()&1u];
            if(frame.size()==static_cast<size_t>(wide3d_width)*192u)
                std::memcpy(frame.data()+static_cast<size_t>(y)*wide3d_width,dev_geometry_wide_line(y),wide3d_width*sizeof(uint32_t));
            if(!y){wide3d_world[completed_frames_for_wide()&1u]=dev_geometry_wide_scene();wide3d_cards[completed_frames_for_wide()&1u]=dev_geometry_stage_cards();
                   const int presented=dev_geometry_presented_mode();
                   wide3d_presented[completed_frames_for_wide()&1u]=scene_room::mode_of(presented);wide3d_room[completed_frames_for_wide()&1u]=scene_room::room_of(presented);
                   wide3d_floor[completed_frames_for_wide()&1u]=dev_geometry_roster_floor();
                   wide3d_dial[completed_frames_for_wide()&1u]=dev_geometry_shifted_dial();
                   wide3d_panel[completed_frames_for_wide()&1u]=dev_geometry_area_panel_top();
                   wide3d_moved[completed_frames_for_wide()&1u]=dev_geometry_ui_groups(nullptr)!=0;}
            const unsigned slot=static_cast<unsigned>(completed_frames_for_wide()&1u);
            if (const uint32_t* row = dev_geometry_page_under_help_line(y)) {
                page_under_help_rows[slot].resize(256u * 192u);
                std::copy_n(row, 256, page_under_help_rows[slot].data() + static_cast<size_t>(y) * 256u);
            } else {
                page_under_help_rows[slot].clear();
            }
            if(wide3d_presented[slot]==dev_full_picture_mode || audit_2d()){
                own3d[slot].resize(256u*192u);std::copy_n(dev_geometry_line(y),256,own3d[slot].data()+static_cast<size_t>(y)*256u);}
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
static void audit_2d_picture();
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
    restored_frame = window_picture_frame = 0;
    restored_sides.data.clear();
    video_resume::map_strip = {};
    video_resume::turn_strip.expect(0);
    job_resume::transition = {};
    sort_resume::prompt = {};
    optimize_resume::prompt = {};
    fitting_resume::back = {};
    dispatch_resume::overview = {};
    bazaar_resume::title = {};
    territory_resume::paper = {};
    shop_resume::stock = {};
    configure_frame_samples();
    effect_frame[0]=effect_frame[1]=false; spell_light={};
    track_effect=frame_directory("IVALICE_DEV_WIDE_EFFECTS")=="1";
    effect_trace=track_effect && frame_directory("IVALICE_DEV_EFFECT_TRACE")=="1";
    checked_light_frames=checked_light_rows=light_pixels_different=0;
    // One 2D scanline worker. The pinned renderer latches each line's registers
    // at submit and fences guest VRAM/palette/OAM/VRAMCNT accesses and frame end.
    is_scene_picture=scene_shown=false;scene_registers={};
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
                    dev_wide_effect::LightRow::layout_now(scene_shown));
                if(effect_trace && effect_frame[completed_frames&1u]!=effect_frame[(completed_frames+1u)&1u])
                    std::fprintf(stderr,"DEV_EFFECT_BOUNDARY next_frame=%llu active=%d\n",
                        static_cast<unsigned long long>(completed_frames+1u),effect_frame[completed_frames&1u]);
                if(effect_frame[completed_frames&1u])spell_light.frame();}
            if(y==144 || y==215)dev_geometry_raster(y);
            if(y==192){uint64_t begin=dev_perf_clock();const DevFprofMark mark=dev_fprof_enter();nds_gpu2d_vblank();nds_gpu2d_finish_frame();dev_fprof_leave(DEV_FPROF_RENDER2D,mark);dev_perf_add(DEV_PERF_2D,begin);++completed_frames;finish_scene_picture();if(effect_trace && effect_frame[(completed_frames-1u)&1u])verify_effect_light();
                if(wide3d_width>256u && video_wide_gate_enabled()){wide_gate_update();if(audit_2d())audit_2d_picture();}capture_visible_if_requested();
                if(sample_next<sample_count && completed_frames==sample_frames[sample_next])capture_sample_frame();
                if(vblank_callback)vblank_callback();
                if(render_scale_check())dev_geometry_scaled_check();
                dev_geometry_raster(192);dev_perf_frame(completed_frames);}
        }
        // Match the selected renderer's scanline latch point, before status HBlank.
        if(y<192 && start<=UINT64_MAX-1584u && start+1584u>system_ticks && start+1584u<=ticks)
            {dev_geometry_time((start+1584u)*2);uint64_t begin=dev_perf_clock();const DevFprofMark mark=dev_fprof_enter();if(effect_frame[completed_frames&1u])
                light_rows[completed_frames&1u][y].capture(spell_light,scene_shown?static_cast<unsigned>(two_screen_scene::width):wide3d_width,effect_trace || audit_2d() || is_scene_checked(),scene_shown); // the middle too: the audit compares it
                // Diagnostic (IVALICE_DEV_EFFECT_TRACE): where the light layer's BG3 bitmap lies on one row.
                if(effect_trace && (y==20u || y==96u || y==170u) && light_rows[completed_frames&1u][y].valid){const auto& lr=light_rows[completed_frames&1u][y];
                    int lo=-1,hi=-1;for(unsigned c=0;c<wide3d_width;++c)if(lr.color[c]&0x8000u){if(lo<0)lo=static_cast<int>(c);hi=static_cast<int>(c);}
                    std::fprintf(stderr,"DEV_EFFECT_ROW frame=%llu y=%u ref=%d,%d pa=%d pc=%d bg=%04x alpha=%04x drawn=%d..%d\n",static_cast<unsigned long long>(completed_frames+1u),y,
                        lr.ref_x,lr.ref_y,lr.pa,lr.pc,lr.bg,lr.alpha,lo,hi);}
            if(y==96u){const unsigned fs=completed_frames&1u;frame_master[fs]=static_cast<uint16_t>(nds_gpu2d_read(0x0400006c,2));
                frame_regs[fs][0]=nds_gpu2d_read(0x04000000,4);frame_regs[fs][1]=nds_gpu2d_read(0x04000050,4);frame_regs[fs][2]=bldy_shadow;upper_light[fs]=upper_light_now();read_scene_registers();}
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
int dev_video_upper_picture(uint16_t* texels){
    const unsigned engine=(power&0x8000u)?0u:1u;const uint32_t base=engine?0x04001000u:0x04000000u; // POWCNT1 bit 15: A above
    const uint8_t* bytes=nds_vram_renderer_palette(static_cast<int>(engine));
    if(!texels || !bytes)return 0;
    std::array<uint16_t,256> palette;std::memcpy(palette.data(),bytes,sizeof palette);
    std::array<uint16_t,4> control;
    for(unsigned i=0;i<4u;++i)control[i]=static_cast<uint16_t>(nds_gpu2d_read(base+8u+2u*i,2));
    const uint32_t display=nds_gpu2d_read(base,4);
    if(title_wide::decode_upper(display,control,
        [&](uint32_t a){return static_cast<unsigned>(nds_vram_read_bg(static_cast<int>(engine),a,1))&255u;},palette.data(),texels))return 1;
    static bool told=false;
    if(!told){told=true;std::fprintf(stderr,"DEV_TITLE_WIDE upper screen %c display=%08x bg=%04x,%04x,%04x,%04x\n",engine?'B':'A',display,control[0],control[1],control[2],control[3]);}
    return 0;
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
 * for wide_gate_rule::hold frames, and 16:9 stays (cutscene-wide-gate, integrated
 * with that change). Presentation
 * only: nothing the guest sees or computes changes. */
static wide_gate_rule::Gate gate_rule;   // the rule itself: dev_wide_gate.hpp
static const int& wide_gate=gate_rule.wide; // -1 off/unknown, 0 = show 4:3, 1 = show wide
static unsigned wide_cover[2];
static uint64_t wide_gate_frame,wide_gate_narrow_frames,wide_gate_switches;
static bool video_wide_gate_enabled();
int dev_video_wide_effect_visible(){return wide_gate==1 || !video_wide_gate_enabled();}
static bool stage_dark=false;
static void wide_gate_reset(){gate_rule.reset();wide_gate_frame=0;wide_gate_narrow_frames=wide_gate_switches=0;}
static void wide_gate_update(){
    if(wide_gate_frame==completed_frames)return; // once per completed frame (window and captures both ask)
    wide_gate_frame=completed_frames;
    if(is_scene_picture){gate_rule.scene_shown();return;} // not a picture of the battle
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
    // Scene boundary: the guest's lower screen is (nearly) black, e.g. a fade.
    const uint32_t* native=nds_gpu2d_framebuffer(1);unsigned dark=0,samples=0;
    for(unsigned i=0;i<256u*192u;i+=7u,++samples)dark+=(native[i]&0xe0e0e0u)==0u;
    const bool boundary=dark*100u>=samples*97u;
    stage_dark=dark*100u>=samples*60u;
    const bool black=boundary && std::all_of(native,native+256u*192u,[](uint32_t p){return (p&0xffffffu)==0u;});
    if(gate_rule.update({wide3d_world[slot],wide3d_cards[slot],wide_cover[0],wide_cover[1],stage_dark,boundary,black,wide3d_presented[slot]==dev_full_picture_mode,wide_gate_rule::empty_light(native)}))++wide_gate_switches;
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
int dev_video_presented_ui_mode(void){ // the window's cards only: a full picture is none of theirs
    const int mode=completed_frames?wide3d_presented[(completed_frames-1u)&1u]:0;
    return mode==dev_full_picture_mode?0:completed_frames?scene_room::pack(mode,wide3d_room[(completed_frames-1u)&1u]):0;
}
int dev_video_dispatch_board(uint32_t* pixels){
    if(!pixels || !completed_frames || wide3d_width<=256u || dev_video_presented_ui_mode()!=3)return 0;
    const auto& layer=wide3d[(completed_frames-1u)&1u];
    if(layer.size()!=size_t(wide3d_width)*192u)return 0;
    const auto offset=(wide3d_width-256u)/2u;
    for(unsigned y=0;y<192;++y){
        const auto* row=layer.data()+size_t(y)*wide3d_width+offset;
        for(unsigned x=0;x<256;++x)
            pixels[256*y+x]=(row[x]>>24)?rgb_from_3d(row[x]):0;
    }
    return 1;
}
int dev_video_page_under_help(uint32_t* pixels) {
    if (!pixels || !completed_frames) {
        return 0;
    }
    const auto& saved = job_resume::transition.background;
    const auto& rows = saved.ready(completed_frames, wide3d_width) && !saved.under_help.empty()
        ? saved.under_help : page_under_help_rows[(completed_frames - 1u) & 1u];
    if (rows.size() != 256u * 192u) {
        return 0;
    }
    std::transform(rows.begin(), rows.end(), pixels, [](uint32_t pixel) { return pixel >> 24 ? rgb_from_3d(pixel) : 0u; });
    return 1;
}
int dev_video_shifted_dial(void){return completed_frames?wide3d_dial[(completed_frames-1u)&1u]:0;}
static bool picture_off(unsigned slot){return wide_gate_rule::display_off(frame_regs[slot][0]);}
// The roster's floor beyond the 16:9 frame (dev_roster_floor.hpp), in the colours the frame's side strips get.
// IVALICE_DEV_ROSTER_FLOOR_CHECK=1 also works out the part the frame shows and counts how much of it is the same: the
// eight rows under the page's added rows, and the last 32 columns.
const uint32_t* dev_video_roster_floor(unsigned* frame_width){
    const auto& saved = job_resume::transition.background;
    if (saved.ready(completed_frames, wide3d_width)) {
        if (frame_width) *frame_width = wide3d_width;
        return saved.scene.data();
    }
    static roster_floor::Beyond floor;static uint64_t drawn=~uint64_t{0};static bool told=false;
    static const bool check=[]{const char* v=std::getenv("IVALICE_DEV_ROSTER_FLOOR_CHECK");return v && v[0]=='1' && !v[1];}();
    if(!completed_frames || wide3d_width<=256u)return nullptr;
    const unsigned slot=static_cast<unsigned>((completed_frames-1u)&1u);
    roster_floor::Pieces& p=wide3d_floor[slot];
    if(!p.any() || picture_off(slot) || effect_frame[slot])return nullptr;
    if(drawn!=completed_frames){
        drawn=completed_frames;
        roster_floor::draw(floor,p,check);
        const auto shown=[&](uint32_t c){return master_bright(blend_bright(rgb_from_3d(c),frame_regs[slot][1],frame_regs[slot][2]),frame_master[slot]);};
        if(floor.ok){
            for(int y=0;y<roster_floor::above+roster_floor::rows;++y)
                for(int x=check || y<roster_floor::above?0:floor.frame;x<roster_floor::width;++x){
                    uint32_t& c=floor.pixel[static_cast<size_t>(y)*roster_floor::width+static_cast<size_t>(x)];c=shown(c);}
        }else if(!told){
            told=true;
            std::fprintf(stderr,"DEV_ROSTER_FLOOR unknown frame=%llu light=%d pattern=%d other=%d: not continued\n",static_cast<unsigned long long>(completed_frames),p.bands,p.tiles,p.strange);
        }
        if(check){
            unsigned top=0,right=0;const auto& frame=wide3d[slot];const unsigned w=wide3d_width;
            if(floor.ok && frame.size()==static_cast<size_t>(w)*192u)for(unsigned y=0;y<192u;++y)for(unsigned x=0;x<w;++x){
                const bool same=shown(frame[static_cast<size_t>(y)*w+x])==floor.pixel[(y+roster_floor::above)*static_cast<size_t>(roster_floor::width)+x];
                top+=y<8u && same;right+=x>=w-32u && same;
            }
            std::fprintf(stderr,"DEV_ROSTER_FLOOR frame=%llu ok=%d mode=%d top=%u/%u right=%u/%u light=%d:%d:%d pattern=%d other=%d\n",static_cast<unsigned long long>(completed_frames),
                         floor.ok?1:0,wide3d_presented[slot],top,w*8u,right,32u*192u,p.bands,p.band[0].y1,p.band[1].y1,p.tiles,p.strange);
        }
    }
    if(!floor.ok)return nullptr;
    if(frame_width)*frame_width=static_cast<unsigned>(floor.frame);
    return floor.pixel.data();
}
int dev_video_area_panel_top(void){
    const unsigned slot=(completed_frames-1u)&1u;
    return completed_frames && !picture_off(slot)?wide3d_panel[slot]:-1;
}
// The same two fades the side strips of the wide picture get (present_wide below), read off black and white.
int dev_video_light(void){
    if(!completed_frames)return 16;
    const unsigned slot=(completed_frames-1u)&1u;
    if(picture_off(slot))return 32; // white
    const auto faded=[&](uint32_t c){
        return static_cast<int>(master_bright(blend_bright(c,frame_regs[slot][1],frame_regs[slot][2]),frame_master[slot])&255u);
    };
    const int black=faded(0u),white=faded(0xffffffu);
    return black?16+(black*16+127)/255:(white*16+127)/255;
}
// Which views were looked at, and how many of their pictures: without it "nothing found" could also mean "never seen".
static struct{int view=-1;uint64_t first=0,last=0,checked=0,skipped=0;}audit_view;
static void audit_2d_view_line(){
    if(audit_view.view>=0)std::fprintf(stderr,"DEV_WIDE_2D_VIEW view=%d frames=%llu..%llu checked=%llu skipped=%llu\n",audit_view.view,static_cast<unsigned long long>(audit_view.first),
        static_cast<unsigned long long>(audit_view.last),static_cast<unsigned long long>(audit_view.checked),static_cast<unsigned long long>(audit_view.skipped));
}
static void audit_2d_picture(){
    const unsigned slot=(completed_frames-1u)&1u;
    if(wide3d_presented[slot]!=audit_view.view){audit_2d_view_line();audit_view={wide3d_presented[slot],completed_frames,completed_frames,0,0};}
    audit_view.last=completed_frames;
    // The Dispatch board (3) stands on a card of ours, which does not wait for the scene gate.
    if((wide_gate!=1 && wide3d_presented[slot]!=3) || own3d[slot].size()!=256u*192u || picture_off(slot)){++audit_view.skipped;return;}
    ++audit_view.checked;
    const uint32_t* native=nds_gpu2d_framebuffer(1);full_over::Unexplained u;
    for(unsigned y=0;y<192u;++y)full_over::unexplained_row(native+size_t(y)*256u,own3d[slot].data()+size_t(y)*256u,u,[&](uint32_t c,unsigned x){
        return full_over::shown_rgb(effect_frame[slot]?light_rows[slot][y].combine(c,x+(wide3d_width-256u)/2u):c,frame_regs[slot][1],frame_regs[slot][2],frame_master[slot]);});
    if(u.all)std::fprintf(stderr,"DEV_WIDE_2D frame=%llu view=%d px=%u left=%u right=%u dispcnt=%08x bld=%08x bldy=%04x master=%04x\n",
        static_cast<unsigned long long>(completed_frames),wide3d_presented[slot],u.all,u.left,u.right,frame_regs[slot][0],frame_regs[slot][1],frame_regs[slot][2],frame_master[slot]);
}
// The sprites over a full picture, read once per picture, right after it is complete.
static full_over::Sprites full_sprites;static uint64_t full_sprites_frame=UINT64_MAX,full_counted=UINT64_MAX;static full_over::Counts full_counts;
static void read_full_sprites(unsigned slot){
    if(full_sprites_frame==completed_frames)return;
    full_sprites_frame=completed_frames;
    const uint8_t *oam=nds_vram_renderer_oam(0),*bytes=nds_vram_renderer_palette(0);
    std::array<uint16_t,256> colors{};if(bytes)std::memcpy(colors.data(),bytes+512,sizeof colors);
    full_sprites.read(oam && bytes?frame_regs[slot][0]:0u,oam,colors.data(),
        [](unsigned a){return static_cast<unsigned>(nds_vram_read_obj(0,a,1))&255u;},nds_gpu2d_read(0x04000008,2)&3u,static_cast<int>((wide3d_width-256u)/2u));
}
static int upper_light_now(){
    const bool a=(power&0x8000u)!=0; // POWCNT1 bit 15: engine A above
    const uint32_t base=a?0x04000000u:0x04001000u,display=nds_gpu2d_read(base,4),blend=nds_gpu2d_read(base+0x50u,4);
    if(wide_gate_rule::display_off(display))return 32;
    const auto master=static_cast<uint16_t>(nds_gpu2d_read(base+0x6cu,2));
    const uint32_t layers=(display>>8)&31u;
    const bool all=layers && (blend&layers)==layers;
    const auto faded=[&](uint32_t c){
        return static_cast<int>(master_bright(all?blend_bright(c,blend|1u,a?bldy_shadow:bldy_shadow_b):c,master)&255u);
    };
    const int black=faded(0u),white=faded(0xffffffu);
    return black?16+(black*16+127)/255:(white*16+127)/255;
}
int dev_video_upper_light(void){return completed_frames?upper_light[(completed_frames-1u)&1u]:16;}
static constexpr unsigned ds_columns = 256;
static constexpr unsigned ds_rows = 192;
static constexpr unsigned lower_screen = 1;

// The scaled picture and the side strips use the same light and fades.
static uint32_t present_3d(uint32_t pixel, unsigned column, unsigned y, unsigned slot);

// A full picture keeps the DS sprites. Their blends and fades have to round exactly as on the DS.
static void write_full_picture_row(uint32_t* destination, const uint32_t* native, const uint32_t* wide,
                                   unsigned margin, unsigned y, unsigned slot) {
    read_full_sprites(slot);
    const uint32_t* original = own3d[slot].data() + static_cast<size_t>(y) * ds_columns;
    const auto shown = [slot, y](uint32_t pixel, unsigned column) {
        const uint32_t lit = effect_frame[slot] ? light_rows[slot][y].combine(pixel, column) : pixel;
        return full_over::shown_rgb(lit, frame_regs[slot][1], frame_regs[slot][2], frame_master[slot]);
    };
    const auto plain = [slot](uint32_t pixel) {
        return full_over::plain_rgb(pixel, frame_master[slot]);
    };
    full_over::Counts row;
    full_over::write_row(destination, native, original, wide, margin, static_cast<int>(y), full_sprites,
                         frame_regs[slot][1], row, shown, plain);

    // Captures and the window can ask for the same picture. Count it only once.
    if (full_counted == completed_frames) {
        return;
    }
    static uint64_t kept = 0;
    static uint64_t reports = 0;
    constexpr unsigned max_reports = 400;
    full_counts.sprite += row.sprite;
    full_counts.kept += row.kept;
    kept += row.kept;
    if (y == ds_rows - 1) {
        if (kept && reports++ < max_reports) {
            std::fprintf(stderr, "DEV_FULL_OVER_KEPT frame=%llu px=%llu\n",
                         static_cast<unsigned long long>(completed_frames), static_cast<unsigned long long>(kept));
        }
        kept = 0;
        full_counted = completed_frames;
    }
}

// Keep the game's 2D composite in the middle. Outside it use the 3D picture, or repeat the nearest
// edge colour wherever the 3D picture is empty. Only the unit views and full pictures replace the middle.
static void write_wide_rows(unsigned screen, const uint32_t* native) {
    constexpr int unit_info = 1;
    constexpr int plain_roster = 2;
    const unsigned slot = (completed_frames - 1u) & 1u;
    const auto& frame = wide3d[slot];
    const unsigned margin = (wide3d_width - ds_columns) / 2;
    wide_own.resize(static_cast<size_t>(wide3d_width) * ds_rows);
    for (unsigned y = 0; y < ds_rows; ++y) {
        const uint32_t* source = native + static_cast<size_t>(y) * ds_columns;
        const uint32_t* wide = frame.data() + static_cast<size_t>(y) * wide3d_width;
        uint32_t* destination = wide_own.data() + static_cast<size_t>(y) * wide3d_width;
        const auto side_rgb = [slot, y](uint32_t pixel, unsigned column) {
            return present_3d(pixel, column, y, slot);
        };
        const bool is_off = picture_off(slot);
        for (unsigned x = 0; x < margin; ++x) {
            const unsigned right = wide3d_width - 1 - x;
            destination[x] = !is_off && (wide[x] >> 24) ? side_rgb(wide[x], x) : source[0];
            destination[right] = !is_off && (wide[right] >> 24) ? side_rgb(wide[right], right)
                                                                  : source[ds_columns - 1];
        }
        const int mode = wide3d_presented[slot];
        if (screen == lower_screen && mode == dev_full_picture_mode &&
            own3d[slot].size() == ds_columns * ds_rows && !is_off) {
            write_full_picture_row(destination, source, wide, margin, y, slot);
            continue;
        }
        // Dispatch uses its separate drawing only on the card.
        const bool is_unit_view = mode == unit_info || mode == plain_roster || mode == dev_bare_scene_mode;
        const bool replace_middle = screen == lower_screen && is_unit_view && !is_off;
        scaled_composite::write_center(destination, source, wide, margin, replace_middle, side_rgb);
    }
}

// The adaptive compositor reports why it used the DS picture through its profile counters.
static const uint32_t* compose_wide(unsigned screen, unsigned* width, bool check_exit) {
    NdsGpu2dProfile before{}, after{};
    nds_gpu2d_profile(&before);
    uint16_t adaptive_width = ds_columns;
    const uint32_t* pixels = nds_gpu2d_adaptive_framebuffer(static_cast<int>(screen), &adaptive_width);
    nds_gpu2d_profile(&after);
    unsigned reason = NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT;
    for (unsigned i = 0; i < NDS_GPU2D_ADAPTIVE_FALLBACK_COUNT; ++i) {
        if (after.adaptive_fallback_frames[i] != before.adaptive_fallback_frames[i]) {
            reason = i;
            ++wide_reason[i];
        }
    }
    if (width) {
        *width = adaptive_width;
    }
    if (reason == NDS_GPU2D_ADAPTIVE_ENGINE_B) {
        if (screen != lower_screen || wide_gate != 1) {
            return pixels;
        }
        // Engine B has no 3D layer. A blank light picture can still fill the width during a reset.
        wide_own.resize(static_cast<size_t>(wide3d_width) * ds_rows);
        if (!wide_gate_rule::fill_empty_light(nds_gpu2d_framebuffer(1), wide_own.data(), wide3d_width)) {
            return pixels;
        }
        if (width) {
            *width = wide3d_width;
        }
        return wide_own.data();
    }
    // The adaptive picture stretches 2D text into the right strip. Build our own on the 3D engine's screen.
    if (width) {
        *width = wide3d_width;
    }
    const uint32_t* native = nds_gpu2d_framebuffer(static_cast<int>(screen));
    write_wide_rows(screen, native);
    if (check_exit && !story_edge::side(wide_own.data(), wide3d_width)) {
        if (width) {
            *width = ds_columns;
        }
        return native;
    }
    ++wide_own_frames;
    return wide_own.data();
}

static const uint32_t* present_wide(unsigned screen, unsigned* width, bool window) {
    if (width) {
        *width = ds_columns;
    }
    if (screen > lower_screen || !completed_frames) {
        return nullptr;
    }
    if (!dev_geometry_enabled() || wide3d_width <= ds_columns) {
        return nds_gpu2d_framebuffer(static_cast<int>(screen));
    }
    if (screen == lower_screen && completed_frames == restored_frame) {
        const auto* native = nds_gpu2d_framebuffer(1);
        if (video_wide_gate_enabled() && wide_gate != 1) {
            return native;
        }
        restored_sides.draw(native, wide3d_width, wide_own);
        // Only a saved, unobstructed roster can be marked ready for the Jobs card.
        if (window && job_resume::transition.draw_center(completed_frames, wide_own, wide3d_width)) {
            wide3d_presented[(completed_frames - 1u) & 1u] = 1;
        }
        if (wide_own.empty()) {
            return native;
        }
        if (width) {
            *width = wide3d_width;
        }
        return wide_own.data();
    }
    bool check_exit = false;
    if (screen == lower_screen && video_wide_gate_enabled()) {
        wide_gate_update();
        // A black stage looks like a fade at both ends of the slide. The geometry request arrives two
        // pictures late, so follow the group already drawn and leave the scene gate untouched.
        const unsigned slot = (completed_frames - 1u) & 1u;
        const uint32_t* original = nds_gpu2d_framebuffer(1);
        static const bool has_hud = frame_directory("IVALICE_DEV_LAYOUT") == "single-hud";
        const bool check_dialogue =
            window && has_hud && stage_dark && !wide3d_presented[slot] && !wide3d_dial[slot];
        if (check_dialogue && !wide3d_moved[slot]) {
            const int edge = story_edge::side(original, ds_columns);
            if (edge) {
                wide_own.resize(static_cast<size_t>(wide3d_width) * ds_rows);
                story_edge::place(wide_own.data(), wide3d_width, original, edge);
                if (width) {
                    *width = wide3d_width;
                }
                return wide_own.data();
            }
        } else if (check_dialogue && !wide_gate) {
            check_exit = true;
        }
        if (!wide_gate && !check_exit) {
            return original;
        }
    }
    return compose_wide(screen, width, check_exit);
}

const uint32_t* dev_video_presented_wide(unsigned screen,unsigned* width){
    return present_wide(screen,width,false);
}
const uint32_t* dev_video_window_wide(unsigned* width){
    const auto* picture = present_wide(1u, width, true);
    window_picture_frame = picture && picture == wide_own.data() ? completed_frames : 0;
    if (window_picture_frame && job_resume::transition.background.draw(completed_frames, wide3d_width, wide_own)) {
        const auto slot = (completed_frames - 1u) & 1u;
        wide3d_presented[slot] = job_resume::unit_view;
        wide3d_room[slot] = {};
    }
    return picture;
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
    if (n < 2u || !completed_frames || scene_shown || completed_frames == restored_frame) {
        return nullptr;
    }
    if(!presented || w1<256u || w1>448u)return nullptr;
    const unsigned rw=dev_geometry_enabled()?dev_geometry_width():256u;
    static const bool measure=[]{
        const char* value=std::getenv("IVALICE_DEV_FINE_TIMING");
        return value && !std::strcmp(value,"1");
    }();
    const bool timed=measure && !capture_diagnostics;
    const uint64_t raster_start=timed?fine_clock_ns():0;
    unsigned hw=0,hh=0,refused=0;
    // The sharper render draws the game's own list, which a full picture's or a bare scene's 16:9 rows were not drawn from.
    const int rows_mode=wide3d_presented[(completed_frames-1u)&1u];
    const bool full=rows_mode==dev_full_picture_mode || rows_mode==dev_bare_scene_mode;
    const uint32_t* hi=(dev_geometry_enabled() && w1<=rw && !full)?dev_geometry_scaled_frame(n,&hw,&hh,&refused):nullptr;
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
    audit_2d_view_line();
    if(full_counted!=UINT64_MAX)std::fprintf(stderr,"DEV_FULL_OVER sprite_px=%llu kept_px=%llu\n",static_cast<unsigned long long>(full_counts.sprite),static_cast<unsigned long long>(full_counts.kept));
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
    if(a<=0x04001054u && a+n>0x04001054u)bldy_shadow_b=static_cast<uint8_t>((v>>(8u*(0x04001054u-a)))&31u);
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
static std::string frame_directory(const char* variable){
#ifdef _WIN32
    size_t size=0;if(getenv_s(&size,nullptr,0,variable) || !size || size>32768)return {};
    std::vector<char> bytes(size);if(getenv_s(&size,bytes.data(),bytes.size(),variable))return {};
    return bytes.data();
#else
    const char* value=std::getenv(variable);return value?value:"";
#endif
}

// ---- a summon over both DS screens (dev_two_screen_scene.hpp) ----
static two_screen_scene::Engine read_engine(uint32_t base, uint8_t fade) {
    two_screen_scene::Engine engine;
    engine.display = nds_gpu2d_read(base, 4);
    engine.blend = static_cast<uint16_t>(nds_gpu2d_read(base + 0x50u, 2));
    engine.master = static_cast<uint16_t>(nds_gpu2d_read(base + 0x6cu, 2));
    engine.fade = fade;
    return engine;
}
// In the middle of the picture: the capture's start bit is only there while it runs.
static void read_scene_registers() {
    constexpr uint16_t main_engine_above = 0x8000; // POWCNT1
    scene_registers.main = read_engine(0x04000000u, bldy_shadow);
    scene_registers.sub = read_engine(0x04001000u, bldy_shadow_b);
    scene_registers.capture = nds_gpu2d_read(0x04000064u, 4);
    scene_registers.main_above = (power & main_engine_above) != 0;
}
// Diagnostic (IVALICE_DEV_SCENE_CHECK=1): builds the DS's own columns too and counts what differs from the two screens
// (DEV_TWO_SCREEN_CHECK), and measures the line between the two halves (DEV_TWO_SCREEN_STEP).
// Sprites that lie on the scene differ by nature; everything else shows a mistake in our arithmetic.
static bool is_scene_checked() {
    static const bool is_on = [] {
        const char* text = std::getenv("IVALICE_DEV_SCENE_CHECK");
        return text && text[0] == '1' && !text[1];
    }();
    return is_on;
}
static void report_scene_check() {
    std::array<unsigned, 2> different{};
    for (int row = 0; row < two_screen_scene::rows; ++row) {
        const int half = row / two_screen_scene::half_rows;
        const uint32_t* screen = nds_gpu2d_framebuffer(half) + row % two_screen_scene::half_rows * two_screen_scene::ds_width;
        const uint32_t* ours = scene_picture.drawn() + row * two_screen_scene::width + two_screen_scene::side_width;
        for (int x = 0; x < two_screen_scene::ds_width; ++x) {
            different[static_cast<size_t>(half)] += ((screen[x] ^ ours[x]) & 0xffffffu) != 0;
        }
    }
    std::fprintf(stderr, "DEV_TWO_SCREEN_CHECK frame=%llu upper=%u lower=%u main_above=%d\n",
                 static_cast<unsigned long long>(completed_frames), different[0], different[1],
                 scene_registers.main_above ? 1 : 0);
}
// A row of the wider 3D picture with the light of BG3 on it, or nullptr while the 3D engine draws the normal width.
static const uint32_t* lit_scene_row(int y) {
    static std::array<uint32_t, two_screen_scene::width> lit;
    const uint32_t* row = dev_geometry_scene_line(y);
    const unsigned slot = static_cast<unsigned>((completed_frames - 1u) & 1u);
    if (!row || !effect_frame[slot]) {
        return row;
    }
    const dev_wide_effect::LightRow& light = light_rows[slot][y];
    for (unsigned x = 0; x < lit.size(); ++x) {
        lit[x] = light.combine(row[x], x);
    }
    return lit.data();
}
static void finish_and_report_step() {
    using two_screen_scene::Step;
    const Step on_the_ds = two_screen_scene::step_between_halves(scene_picture.drawn());
    scene_picture.finish();
    const Step shown = two_screen_scene::step_between_halves(scene_picture.pixels());
    std::fprintf(stderr, "DEV_TWO_SCREEN_STEP frame=%llu ds=%.2f shown=%.2f ds_brightness=%.2f shown_brightness=%.2f\n",
                 static_cast<unsigned long long>(completed_frames), on_the_ds.pixels, shown.pixels, on_the_ds.brightness,
                 shown.brightness);
}
// Called when a picture is finished and the 3D engine still has its rows.
static void finish_scene_picture() {
    const bool was_shown = scene_shown;
    is_scene_picture = two_screen_scene::is_scene(scene_registers, is_scene_picture);
    scene_shown = is_scene_picture && dev_geometry_shows_scenes();
    dev_geometry_set_scene(scene_shown);
    if (scene_shown != was_shown) {
        std::fprintf(stderr, "DEV_TWO_SCREEN_SCENE on=%d frame=%llu\n", scene_shown ? 1 : 0,
                     static_cast<unsigned long long>(completed_frames));
    }
    if (!scene_shown) {
        return;
    }
    if (!was_shown) {
        scene_picture.start();
    }
    if (is_scene_checked()) {
        scene_picture.add(scene_registers, lit_scene_row, two_screen_scene::all_columns);
        report_scene_check();
    } else {
        scene_picture.add(scene_registers, lit_scene_row, two_screen_scene::both_sides);
    }
    scene_picture.set_middle(nds_gpu2d_framebuffer(0), nds_gpu2d_framebuffer(1));
    if (is_scene_checked()) {
        finish_and_report_step();
    } else {
        scene_picture.finish();
    }
}
const uint32_t* dev_video_two_screen_scene(unsigned* width, unsigned* height) {
    if (!scene_shown) {
        return nullptr;
    }
    *width = two_screen_scene::width;
    *height = two_screen_scene::rows;
    return scene_picture.pixels();
}
// Outside a summon the variable-length scene section used to be empty. Older readers skip its
// payload in that case. A summon always keeps its original format and both halves of the picture.
static void snapshot_sides(DevSnap* snap) {
    std::vector<uint32_t> sides;
    if (dev_snap_saving(snap) && completed_frames && window_picture_frame == completed_frames) {
        uint32_t flags = dev_geometry_save_hud();
        if (video_resume::turn_strip.settled_frame == completed_frames) {
            flags |= video_resume::settled_queue;
        } else {
            const auto strip = video_resume::map_strip.flags(completed_frames);
            flags |= video_resume::with_panel_row(strip, dev_video_area_panel_top());
        }
        sides = video_resume::save(wide_own, wide3d_width, flags);
        unsigned floor_width = 0;
        const auto* floor = job_resume::transition.menu_slot ? dev_video_roster_floor(&floor_width) : nullptr;
        job_resume::transition.append(sides, completed_frames, dev_video_presented_ui_mode(), wide_own, wide3d_width,
                                      floor_width == wide3d_width ? floor : nullptr,
                                      &page_under_help_rows[(completed_frames - 1u) & 1u]);
        sort_resume::prompt.append(sides, completed_frames);
        optimize_resume::prompt.append(sides, completed_frames);
        fitting_resume::back.append(sides, completed_frames);
        shop_resume::stock.append(sides, completed_frames);
    }
    // The formation can be held over a regular-width picture with no saved side columns.
    if (dev_snap_saving(snap) && completed_frames) {
        dispatch_resume::overview.append(sides, completed_frames);
        bazaar_resume::title.append(sides, completed_frames);
        territory_resume::paper.append(sides, completed_frames);
    }
    const void* loaded = nullptr;
    const size_t size = dev_snap_vblob(snap, "scene", sides.data(), sides.size() * sizeof(uint32_t), &loaded);
    if (!dev_snap_saving(snap)) {
        const size_t edges = video_resume::valid_width(wide3d_width)
                                 ? video_resume::words(wide3d_width) * sizeof(uint32_t) : 0;
        const size_t payload = job_resume::transition.read(loaded, size, edges, completed_frames);
        const size_t picture = sort_resume::prompt.read(loaded, payload, edges, completed_frames);
        const size_t base = optimize_resume::prompt.read(loaded, picture, edges, completed_frames);
        const size_t after_fitting = fitting_resume::back.read(loaded, base, edges, completed_frames);
        const size_t side_bytes = shop_resume::stock.read(loaded, after_fitting, edges, completed_frames);
        const size_t after_dispatch = dispatch_resume::overview.read(loaded, side_bytes, edges, completed_frames);
        const size_t after_bazaar = bazaar_resume::title.read(loaded, after_dispatch, edges, completed_frames);
        const size_t remaining = territory_resume::paper.read(loaded, after_bazaar, edges, completed_frames);
        restored_sides.load(loaded, remaining, wide3d_width);
        if (remaining && restored_sides.data.empty()) {
            dispatch_resume::overview = {};
            bazaar_resume::title = {};
            territory_resume::paper = {};
        }
        if (restored_sides.data.empty()) {
            job_resume::transition = {};
            sort_resume::prompt = {};
            optimize_resume::prompt = {};
            fitting_resume::back = {};
            shop_resume::stock = {};
        }
        dev_geometry_load_hud(restored_sides.hud());
        restored_frame = completed_frames;
        video_resume::map_strip.expect(restored_sides.settled_map(), completed_frames);
        video_resume::turn_strip.expect(restored_sides.has_settled_queue() ? completed_frames : 0);
        window_picture_frame = 0;
    }
}

static void snapshot_scene(DevSnap* snap) {
    DEV_SNAP(snap, is_scene_picture);
    DEV_SNAP(snap, scene_shown);
    if (!scene_shown) {
        snapshot_sides(snap);
        return;
    }
    two_screen_scene::Picture::Kept& kept = scene_picture.kept();
    const void* loaded = nullptr;
    const size_t size = dev_snap_vblob(snap, "scene", &kept, sizeof(kept), &loaded);
    if (dev_snap_saving(snap)) {
        return;
    }
    restored_frame = window_picture_frame = 0;
    restored_sides.data.clear();
    video_resume::map_strip = {};
    video_resume::turn_strip.expect(0);
    job_resume::transition = {};
    sort_resume::prompt = {};
    optimize_resume::prompt = {};
    fitting_resume::back = {};
    dispatch_resume::overview = {};
    bazaar_resume::title = {};
    territory_resume::paper = {};
    shop_resume::stock = {};
    dev_geometry_load_hud(0);
    if (size != sizeof(kept)) {
        dev_snap_fail(snap, "snapshot: the kept halves of the summon are missing");
    }
    scene_picture.start();
    std::memcpy(&scene_picture.kept(), loaded, size);
}
// Developer snapshots (dev_snapshot.h): the video clock and the registers this adapter keeps.
// VRAM/palette/OAM and both 2D engines are stored by dev_snapshot_video.cpp (the pinned
// renderer's own savestate export/import). Only the completed picture needs stored side pixels.
void dev_video_snapshot(DevSnap* snap){
    DEV_SNAP(snap,power);DEV_SNAP(snap,display3d);DEV_SNAP(snap,system_ticks);DEV_SNAP(snap,completed_frames);
    DEV_SNAP(snap,next_video_edge);DEV_SNAP(snap,render_xpos);DEV_SNAP(snap,captured_visible);
    DEV_SNAP(snap,frame_master);DEV_SNAP(snap,frame_regs);DEV_SNAP(snap,bldy_shadow);DEV_SNAP(snap,effect_frame);
    snapshot_scene(snap);
}
// After a load: frame samples at or before the restored frame are skipped; the restored frame
// itself is written if it is one (from the restored front buffer).
// The reserved v2 header word is checksummed but outside the machine layout.
// Old files contain zero. Keep the two stage flags and pending hold with the
// width so a rewind cannot inherit the scene we just left.
static constexpr uint32_t display_tag=0x57470100u;
static_assert(wide_gate_rule::hold<=32);
uint32_t dev_video_snapshot_display(){
    if(wide3d_width<=256u || !video_wide_gate_enabled() || wide_gate<0)return 0;
    return display_tag | unsigned(wide_gate) | (unsigned(gate_rule.stage_on)<<1) |
        (unsigned(gate_rule.stage_opened)<<2) | (gate_rule.streak<<3);
}
void dev_video_snapshot_loaded(uint32_t display){
    // These annotations describe a render from before the load, even when its frame number matches.
    if (restored_frame && wide3d_width > ds_columns) {
        const unsigned slot = (restored_frame - 1u) & 1u;
        wide3d_presented[slot] = 0;
        wide3d_room[slot] = {};
        wide3d_dial[slot] = 0;
        wide3d_panel[slot] = restored_sides.panel_top();
        wide3d_moved[slot] = false;
        wide3d_floor[slot] = {};
        page_under_help_rows[slot].clear();
    }
    if (scene_shown) {
        scene_picture.draw_only_kept();
        scene_picture.set_middle(nds_gpu2d_framebuffer(0), nds_gpu2d_framebuffer(1));
        scene_picture.show_drawn();
    }
    if(wide3d_width>256u && video_wide_gate_enabled()){
        const unsigned streak=(display>>3)&31u;
        const bool known=(display&0xffffff00u)==display_tag && streak<wide_gate_rule::hold;
        gate_rule.wide=known?int(display&1u):-1;
        gate_rule.streak=known?streak:0;
        gate_rule.dim=0; // at most dim_hold pictures; not stored
        gate_rule.stage_on=known && (display&2u);
        gate_rule.stage_opened=known && (display&4u);
        // The side buffers still belong to the previous scene. Wait for a
        // fresh frame before measuring them, including for legacy snapshots.
        wide_gate_frame=completed_frames;
        std::fprintf(stderr,"DEV_VIDEO_GATE_RESTORED frame=%llu gate=%d streak=%u\n",
            static_cast<unsigned long long>(completed_frames),wide_gate,gate_rule.streak);
    }
    while(sample_next<sample_count && sample_frames[sample_next]<completed_frames)++sample_next;
    if(sample_next<sample_count && sample_frames[sample_next]==completed_frames)capture_sample_frame();
}

#include "dev_video_captures.inc"
