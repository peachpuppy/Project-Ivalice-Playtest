// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, 2026-11-11. Interfaces derive from
// melonDS, copyright2016-2024 melonDS team; pinned ndsrecomp shims/modifications
// copyright2026 Matthew Stanley. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
// Optional LOCAL development: no guest CPU, full runner or frontend linkage.
#include "dev_geometry.h"
#include "dev_gxwait.h"
#include "dev_video.h"
#include "dev_perf.h"
#include "dev_frame_profile.h"
#include "NDS.h"
#include "GPU3D_Soft.h"
#include "dev_snapshot.h"
#include "vram.h"
#include "dev_ui_shift.hpp"
#include "dev_ui_system.hpp"
#include "dev_wide_effect.hpp"
#include "dev_render_scale.hpp"
#include <memory>
#include <array>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
static std::unique_ptr<melonDS::NDS> machine;
static dev_wide_effect::SpellWings spell_wings;
static uint32_t irq_level;
static bool fifo_stalled;
static uint16_t power;
static uint64_t texture_generation,palette_generation;
namespace melonDS {
void NDS::SetIRQ(u32 cpu,u32 bit){if(cpu || bit!=21)dev_fail("unexpected geometry IRQ");irq_level|=1u<<bit;}
void NDS::ClearIRQ(u32 cpu,u32 bit){if(cpu || bit!=21)dev_fail("unexpected geometry IRQ clear");irq_level&=~(1u<<bit);}
void NDS::CheckDMAs(u32 cpu,u32 mode){if(cpu || mode!=7)dev_fail("unexpected geometry DMA request"); /* Scheduler samples FIFO level; never recurse into DMA here. */}
void NDS::GXFIFOStall(){fifo_stalled=true;}
void NDS::GXFIFOUnstall(){fifo_stalled=false;}
template<size_t N,unsigned Bits> static bool refresh(u8 (&view)[N],NonStupidBitField<Bits>& dirty,void (*copy)(uint8_t*),uint64_t& generation,u64& version){
    uint64_t next=nds_vram_texture_generation();if(next==generation)return false;generation=next;
    static std::array<uint8_t,N> fresh{};copy(fresh.data());bool changed=false;
    for(size_t offset=0;offset<N;offset+=VRAMDirtyGranularity){
        if(std::memcmp(view+offset,fresh.data()+offset,VRAMDirtyGranularity)){
            std::memcpy(view+offset,fresh.data()+offset,VRAMDirtyGranularity);dirty[static_cast<unsigned>(offset/VRAMDirtyGranularity)]=true;changed=true;
        }
    }
    if(changed)++version;
    return changed;
}
bool GPU::MakeVRAMFlat_TextureCoherent(NonStupidBitField<1024>& dirty) noexcept {
    if(FrozenTextureViews)return false;
    return refresh(VRAMFlat_Texture,dirty,nds_vram_copy_texture,texture_generation,TextureViewVersion);
}
bool GPU::MakeVRAMFlat_TexPalCoherent(NonStupidBitField<256>& dirty) noexcept {
    if(FrozenTextureViews)return false;
    return refresh(VRAMFlat_TexPal,dirty,nds_vram_copy_texpal,palette_generation,TexPalViewVersion);
}
namespace Platform {
struct Thread {std::thread worker;explicit Thread(std::function<void()> job):worker(std::move(job)){} };
struct Semaphore {std::mutex mutex;std::condition_variable condition;unsigned count=0;};
void Log(LogLevel level,const char* format,...){
    if(level<Warn)return;
    va_list args;va_start(args,format);std::vfprintf(stderr,format,args);va_end(args);
}
Thread* Thread_Create(std::function<void()> job){return new Thread(std::move(job));}
void Thread_Wait(Thread* thread){if(thread && thread->worker.joinable())thread->worker.join();}
void Thread_Free(Thread* thread){Thread_Wait(thread);delete thread;}
Semaphore* Semaphore_Create(){return new Semaphore;}
void Semaphore_Free(Semaphore* semaphore){delete semaphore;}
void Semaphore_Reset(Semaphore* semaphore){std::lock_guard lock(semaphore->mutex);semaphore->count=0;}
void Semaphore_Wait(Semaphore* semaphore){std::unique_lock lock(semaphore->mutex);semaphore->condition.wait(lock,[&]{return semaphore->count!=0;});--semaphore->count;}
void Semaphore_Post(Semaphore* semaphore,int count){if(count<0)dev_fail("invalid geometry semaphore count");{std::lock_guard lock(semaphore->mutex);semaphore->count+=static_cast<unsigned>(count);}semaphore->condition.notify_all();}
}
}
static melonDS::GPU3D& device(){if(!machine)dev_fail("geometry device not initialized");return machine->GPU.GPU3D;}
extern "C" int dev_geometry_enabled(){return 1;}
extern "C" void dev_geometry_reset(){
    machine.reset();spell_wings.reset();irq_level=0;fifo_stalled=false;power=0;texture_generation=palette_generation=UINT64_MAX;
    machine=std::make_unique<melonDS::NDS>();auto& gpu=device();gpu.Reset();gpu.SetRenderWidth(256);gpu.SetGuestWideProjection(false);
    // Render each 3D frame on one worker thread, started at VCount215 from the
    // same latched polygons and texture snapshot. The 2D compositor waits per
    // scanline for finished rows and VCount144 waits for the whole frame
    // before the next VBlank swap, so the pixels are those of inline rendering.
    static_cast<melonDS::SoftRenderer&>(gpu.GetCurrentRenderer()).SetThreaded(true,machine->GPU);
    gpu.NativeProjectionCache.enabled=false;
}
static void rows_report();static void early_report();static void presented_report();
extern "C" void dev_geometry_shutdown(){if(machine){rows_report();early_report();presented_report();}machine.reset();irq_level=0;fifo_stalled=false;}
extern "C" int dev_geometry_address(unsigned cpu,uint32_t a){return !cpu && ((a>=0x04000060 && a<0x04000064)||(a>=0x04000320 && a<0x040006a4));}
static void access(uint32_t a,unsigned n){if((n!=1 && n!=2 && n!=4) || (a&(n-1)) || !dev_geometry_address(0,a) || !dev_geometry_address(0,a+n-1))dev_fail("invalid geometry register access");}
// Geometry busy-read census (IVALICE_DEV_NATIVE_GXWAIT, dev_gxwait.h): counts
// why a GXSTAT read found the engine busy. It never changes the engine.
static unsigned gx_census,gx_last_class;
static unsigned long long gx_busy_reads[DEV_GXWAIT_CLASSES];
// Wait jump (IVALICE_DEV_NATIVE_WAIT_JUMP=1): a held poll step reuses its first busy
// GXSTAT read; count the reads it did not perform in that read's class.
extern "C" void dev_geometry_native_wait_repeat(unsigned long long reads){if(gx_census)gx_busy_reads[gx_last_class]+=reads;}
extern "C" void dev_geometry_set_native_wait(unsigned mode){gx_census=mode!=0;for(auto& count:gx_busy_reads)count=0;}
extern "C" void dev_geometry_native_wait_report(){
    if(!gx_census)return;
    std::fprintf(stderr,"DEV_NATIVE_GXWAIT_CENSUS busy_reads=flush:%llu,queued:%llu,latency:%llu,disabled:%llu\n",
        gx_busy_reads[DEV_GXWAIT_FLUSH],gx_busy_reads[DEV_GXWAIT_QUEUED],gx_busy_reads[DEV_GXWAIT_LATENCY],gx_busy_reads[DEV_GXWAIT_DISABLED]);
}
static void busy_census(melonDS::GPU3D& gpu){
    if(!(gpu.GXStat&DEV_GXWAIT_BUSY))return;
    gx_last_class=dev_gxwait_class(gpu.GeometryEnabled,gpu.FlushRequest!=0,
        !gpu.CmdFIFO.IsEmpty() || !gpu.CmdPIPE.IsEmpty() || !gpu.CmdStallQueue.IsEmpty());
    ++gx_busy_reads[gx_last_class];
}
// Can the GXFIFO IRQ level change before the next VBlank without a CPU write?
// Not while a swap is pending (the engine is frozen until VBlank) or while
// nothing is queued (the FIFO level cannot move).
extern "C" int dev_geometry_fifo_static(){
    if(!machine)return 1;
    auto& gpu=device();
    return gpu.FlushRequest!=0 || (gpu.CmdFIFO.IsEmpty() && gpu.CmdPIPE.IsEmpty() && gpu.CmdStallQueue.IsEmpty());
}
extern "C" uint32_t dev_geometry_read(uint32_t a,unsigned n){
    access(a,n);auto& gpu=device();
    if(gx_census && a<=0x04000603u && a+n>0x04000603u)busy_census(gpu);
    if(a>=0x04000630 && a+n<=0x04000636){uint32_t value=0;for(unsigned i=0;i<n;++i)value|=uint32_t{gpu.Read16((a+i)&~1u)>>(((a+i)&1u)*8)&255u}<<(8*i);return value;}
    if(!((a>=0x04000060 && a+n<=0x04000064)||(a>=0x04000320 && a+n<=0x04000324)||
        (a>=0x04000600 && a+n<=0x04000608)||(a>=0x04000620 && a+n<=0x04000630)||(a>=0x04000640 && a+n<=0x040006a4)))dev_fail("geometry write-only/register read unavailable");
    uint32_t value=gpu.Read32(a&~3u);return (value>>((a&3u)*8))&(n==4?UINT32_MAX:(1u<<(8*n))-1u);
}
extern "C" void dev_geometry_write(uint32_t a,uint32_t value,unsigned n){
    access(a,n);auto& gpu=device();
    if(a>=0x04000060 && a<0x04000064){
        if(a>=0x04000062)return;
        unsigned shift=(a&3u)*8;uint32_t mask=n==4?UINT32_MAX:((1u<<(8*n))-1u)<<shift;
        uint32_t next=(gpu.Read16(0x04000060)&~mask&~0x3000u)|((value<<shift)&mask);gpu.Write16(0x04000060,static_cast<uint16_t>(next));return;
    }
    if(n==1)gpu.Write8(a,static_cast<uint8_t>(value));else if(n==2)gpu.Write16(a,static_cast<uint16_t>(value));else gpu.Write32(a,value);
}
extern "C" void dev_geometry_power(uint16_t value){power=value;device().SetEnabled((value&8)!=0,(value&4)!=0);}
extern "C" void dev_geometry_time(uint64_t cycles){if(!machine)return;if(cycles<machine->ARM9Timestamp)return;machine->ARM9Timestamp=cycles;const DevFprofMark mark=dev_fprof_enter();device().Run();dev_fprof_leave(DEV_FPROF_GEOMETRY,mark);}
// IVALICE_DEV_3D_WAIT=vblank (region code, docs/DEV_LOG_REGION_CODE_20261126.md; default 144 =
// unchanged): wait for the 3D worker's whole frame just before the VBlank swap (line 192)
// instead of at line 144. The worker reads only what VBlank (polygon list, latched render
// registers) and VCount215 (texture snapshot) write, and the 2D lines 144..191 still wait in
// GetLine for each finished row, so pixels are the same; the game thread overlaps 48 more
// lines of its own work with the worker. No guest-visible state depends on the wait.
static bool late_3d_wait(){
    static const int mode=[]{const char* v=std::getenv("IVALICE_DEV_3D_WAIT");
        if(!v || !*v || !std::strcmp(v,"144"))return 0;
        if(!std::strcmp(v,"vblank"))return 1;
        dev_fail("IVALICE_DEV_3D_WAIT must be 144 or vblank");return 0;}();
    return mode!=0;
}
// IVALICE_DEV_3D_ROWS=worker|check (gx rows, docs/DEV_LOG_GX_ROWS_20261126.md; default
// `submit` = unchanged): the staged 2D renderer (tools/prepare_dev_video_source.py) no longer
// copies a line's 3D row on the game thread at submit. dev_geometry_line_defer latches, at
// submit and in line order, exactly what GPU3D::GetLine reads from guest-written state (the
// RENDER X scroll and AbortFrame); the thread that later renders the 2D line calls
// dev_geometry_line_fetch, which waits until the 3D worker has finished that row
// (RenderedScanlines > y, the same condition SoftRenderer::GetLine waits for) without consuming
// scanline-semaphore tokens and scrolls it into the line job's own buffer instead of the shared
// GPU3D::ScrolledLine. Finished rows are not written again until the next 3D frame starts at
// VCount215 (or a line-0 restart), and every 2D line job is drained at line 192 first, so the
// pixels are those of the copy at submit. `check` also keeps every fetched row and compares it
// at line 192 with the finished frame's row.
namespace {
template<typename Tag,typename Tag::type Member> struct DevRowsAccess {friend typename Tag::type dev_rows_member(Tag){return Member;}};
struct DevRowsProgress {using type=std::atomic_int melonDS::SoftRenderer::*;friend type dev_rows_member(DevRowsProgress);};
struct DevRowsSemaphore {using type=melonDS::Platform::Semaphore* melonDS::SoftRenderer::*;friend type dev_rows_member(DevRowsSemaphore);};
// Explicit instantiation may name private members; the renderer itself is not changed.
template struct DevRowsAccess<DevRowsProgress,&melonDS::SoftRenderer::RenderedScanlines>;
template struct DevRowsAccess<DevRowsSemaphore,&melonDS::SoftRenderer::Sema_ScanlineCount>;
struct DevRowsRenderDone {using type=melonDS::Platform::Semaphore* melonDS::SoftRenderer::*;friend type dev_rows_member(DevRowsRenderDone);};
template struct DevRowsAccess<DevRowsRenderDone,&melonDS::SoftRenderer::Sema_RenderDone>;
}
static int rows_mode(){
    static const int mode=[]{const char* v=std::getenv("IVALICE_DEV_3D_ROWS");
        if(!v || !*v || !std::strcmp(v,"submit"))return 0;
        if(!std::strcmp(v,"worker"))return 1;
        if(!std::strcmp(v,"check"))return 2;
        dev_fail("IVALICE_DEV_3D_ROWS must be submit, worker or check");return 0;}();
    return mode;
}
static std::array<std::array<uint32_t,256>,192> rows_copy;
static std::array<uint32_t,192> rows_token;
static unsigned long long rows_checked,rows_direct,rows_frames;
static constexpr uint32_t ROW_DEFERRED=0x80000000u,ROW_ABORTED=0x10000u;
static melonDS::SoftRenderer& soft_renderer(){return static_cast<melonDS::SoftRenderer&>(device().GetCurrentRenderer());}
// speed-965 diagnostics (IVALICE_DEV_2D_STATS, dev_video.cpp): fetches that had to wait for
// their row and the time spent waiting, from any thread. Counting changes no pixel.
static std::atomic<unsigned long long> rows_waits{0},rows_wait_ns{0};
extern "C" void dev_geometry_rows_wait(unsigned long long* waits,unsigned long long* nanoseconds){
    *waits=rows_waits.load(std::memory_order_relaxed);*nanoseconds=rows_wait_ns.load(std::memory_order_relaxed);
}
static const uint32_t* finished_row(melonDS::SoftRenderer& soft,int y){
    std::atomic_int& done=soft.*dev_rows_member(DevRowsProgress{});
    if(done.load(std::memory_order_acquire)<=y){
        const auto begin=std::chrono::steady_clock::now();
        // Every progress store is followed by a post under this mutex, so no wakeup is lost.
        melonDS::Platform::Semaphore* const semaphore=soft.*dev_rows_member(DevRowsSemaphore{});
        {
            std::unique_lock lock(semaphore->mutex);
            semaphore->condition.wait(lock,[&]{return done.load(std::memory_order_acquire)>y;});
        }
        rows_waits.fetch_add(1,std::memory_order_relaxed);
        rows_wait_ns.fetch_add(static_cast<unsigned long long>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-begin).count()),std::memory_order_relaxed);
    }
    return soft.GetLine(y); // progress > y: returns the row without waiting or taking a token
}
// GPU3D::GetLine's RENDER X scroll at the fixed 256-pixel width, into a caller-owned row.
static void scrolled_row(const uint32_t* raw,uint32_t token,uint32_t* out){
    if(token&ROW_ABORTED){std::fill_n(out,256,0u);return;}
    const int xpos=static_cast<int>(token&0x1ffu);
    if(!xpos){std::copy_n(raw,256,out);return;}
    if(xpos&0x100){const int shift=std::min(512-xpos,256);std::fill_n(out,shift,0u);std::copy_n(raw,256-shift,out+shift);}
    else{std::copy_n(raw+xpos,256-xpos,out);std::fill_n(out+(256-xpos),xpos,0u);}
}
extern "C" int dev_geometry_rows_deferred(){return rows_mode()!=0;}
extern "C" uint32_t dev_geometry_line_defer(int y){
    // Widescreen (IVALICE_DEV_WIDE): rows stay copied at submit, where the wide row is captured too.
    if(!rows_mode() || device().GetRenderWidth()!=256u)return 0;
    if(y<0 || y>=192)dev_fail("invalid geometry scanline");
    auto& gpu=device();return ROW_DEFERRED|(gpu.AbortFrame?ROW_ABORTED:0u)|gpu.GetRenderXPos();
}
extern "C" void dev_geometry_line_fetch(int y,uint32_t token,uint32_t* out){
    if(!(token&ROW_DEFERRED) || y<0 || y>=192)dev_fail("invalid deferred 3D row");
    scrolled_row((token&ROW_ABORTED)?nullptr:finished_row(soft_renderer(),y),token,out);
    if(rows_mode()==2){std::copy_n(out,256,rows_copy[static_cast<unsigned>(y)].data());rows_token[static_cast<unsigned>(y)]=token;}
}
// Line 192, after every 2D line job of the frame has been drained.
static void rows_check(){
    if(rows_mode()!=2)return;
    auto& soft=soft_renderer();std::array<uint32_t,256> expected;
    for(int y=0;y<192;++y){const uint32_t token=rows_token[static_cast<unsigned>(y)];if(!token)continue;
        // Where the latched state still matches, compare with melonDS's own GetLine (no wait
        // and no token now; its shared scratch row is free once the 2D jobs are drained).
        auto& gpu=device();
        if(!(token&ROW_ABORTED) && !gpu.AbortFrame && (token&0x1ffu)==gpu.GetRenderXPos()){std::copy_n(gpu.GetLine(y),256,expected.data());++rows_direct;}
        else scrolled_row((token&ROW_ABORTED)?nullptr:finished_row(soft,y),token,expected.data());
        if(expected!=rows_copy[static_cast<unsigned>(y)]){std::fprintf(stderr,"DEV_3D_ROWS_CHECK mismatch frame=%llu row=%d\n",rows_frames,y);dev_fail("deferred 3D row differs from the finished row");}
        rows_token[static_cast<unsigned>(y)]=0;++rows_checked;}
    ++rows_frames;
}
static void rows_report(){if(rows_mode()==2)std::fprintf(stderr,"DEV_3D_ROWS_CHECK rows=%llu against_getline=%llu frames=%llu mismatches=0\n",rows_checked,rows_direct,rows_frames);}
// IVALICE_DEV_3D_START=192 (gx rows; default 215 = unchanged): start the 3D worker's next frame
// right after the VBlank swap at line 192 instead of at VCount215, 23 lines earlier. Everything
// the render reads is latched by VBlank (polygon list, render registers, tables) except the
// texture/palette snapshot that VCount215 takes. That snapshot changes only when
// nds_vram_texture_generation moves (VRAMCNT remap, capture write, reset): at line 215 an
// unchanged generation means VCount215 would have taken exactly the same snapshot, so the early
// frame stands; otherwise the early frame is finished and discarded and VCount215 renders the
// frame again as before. A moved generation with the same texture and palette bytes as the
// early snapshot also keeps the early frame: VCount215's refresh would then change no byte of
// the flat views (it compares content), so it would render from the same snapshot; only the
// remembered generation is advanced, as that refresh would do. The previous frame is complete at 192 (VCount144 waited at 144 or just
// before VBlank) and every 2D line job of it has been drained, so its rows are no longer read.
static int early_3d_start(){
    static const int mode=[]{const char* v=std::getenv("IVALICE_DEV_3D_START");
        if(!v || !*v || !std::strcmp(v,"215"))return 0;
        if(!std::strcmp(v,"192"))return 1;
        if(!std::strcmp(v,"check"))return 2;
        dev_fail("IVALICE_DEV_3D_START must be 215, 192 or check");return 0;}();
    return mode;
}
static bool early_started;
static unsigned long long early_frames,early_kept,early_same,early_rerendered;
// Read-only: the 3D worker may be reading the flat views; this only compares them.
static bool snapshot_bytes_unchanged(){
    auto& gpu=machine->GPU;
    static std::array<uint8_t,sizeof gpu.VRAMFlat_Texture> texture;static std::array<uint8_t,sizeof gpu.VRAMFlat_TexPal> palette;
    nds_vram_copy_texture(texture.data());if(std::memcmp(texture.data(),gpu.VRAMFlat_Texture,texture.size()))return false;
    nds_vram_copy_texpal(palette.data());return !std::memcmp(palette.data(),gpu.VRAMFlat_TexPal,palette.size());
}
static void render_3d_frame(melonDS::GPU3D& gpu){uint64_t begin=dev_perf_clock();const DevFprofMark mark=dev_fprof_enter();gpu.VCount215(machine->GPU);dev_fprof_leave(DEV_FPROF_RENDER3D,mark);dev_perf_add(DEV_PERF_3D,begin);}
static unsigned long long early_checked;
static std::array<std::array<uint32_t,256>,192> early_rows;
// `check` (192 start plus this): every kept early frame is finished and kept aside, VCount215
// then renders the frame again exactly as the default does, and its 192 rows must equal the
// early frame's. The re-render compares the whole texture and palette content again (as if
// the generation had moved), so a snapshot that is not byte-equal would show up here too.
// The extra RenderDone token the check consumes is given back.
static void early_check(melonDS::GPU3D& gpu){
    auto& soft=soft_renderer();gpu.VCount144(machine->GPU);
    for(int y=0;y<192;++y)std::copy_n(soft.GetLine(y),256,early_rows[static_cast<unsigned>(y)].data());
    texture_generation=palette_generation=UINT64_MAX;
    render_3d_frame(gpu);
    melonDS::Platform::Semaphore* const done=soft.*dev_rows_member(DevRowsRenderDone{});
    melonDS::Platform::Semaphore_Wait(done);
    for(int y=0;y<192;++y)if(!std::equal(early_rows[static_cast<unsigned>(y)].begin(),early_rows[static_cast<unsigned>(y)].end(),soft.GetLine(y))){
        std::fprintf(stderr,"DEV_3D_START_CHECK mismatch frame=%llu row=%d\n",early_frames,y);dev_fail("early 3D frame differs from the VCount215 frame");}
    melonDS::Platform::Semaphore_Post(done,1);++early_checked;
}
static void early_report(){if(early_3d_start())std::fprintf(stderr,"DEV_3D_START early=%llu kept=%llu (same_bytes=%llu) rerendered=%llu checked=%llu mismatches=0\n",early_frames,early_kept,early_same,early_rerendered,early_checked);}
// Diagnostic (IVALICE_DEV_POLY_DUMP=frame[,frame...]): the polygon list swapped
// in at that frame's VBlank (the next picture), one line per polygon.
static bool poly_dump_now; // this VBlank's list is being dumped (shift_ui then logs its plan too)
static void poly_dump(){
    poly_dump_now=false;
    static std::array<uint64_t,8> frames{};static int count=-1;
    if(count<0){count=0;const char* text=std::getenv("IVALICE_DEV_POLY_DUMP");
        while(text && *text && count<8){char* end;frames[static_cast<size_t>(count++)]=std::strtoull(text,&end,10);text=*end==','?end+1:end;if(end==text && *end!=',')break;}}
    if(!count)return;
    const uint64_t frame=dev_video_frames();
    if(std::find(frames.begin(),frames.begin()+count,frame)==frames.begin()+count)return;
    auto& gpu=device();
    poly_dump_now=true;
    std::fprintf(stderr,"DEV_POLY_DUMP frame=%llu polygons=%u\n",static_cast<unsigned long long>(frame),gpu.RenderNumPolygons);
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        std::fprintf(stderr,"DEV_POLY %u attr=%08x tex=%08x pal=%04x n=%u tr=%d persp=%d wbuf=%d deg=%d",i,p->Attr,p->TexParam,p->TexPalette,p->NumVertices,
                     p->Translucent?1:0,p->PerspectiveProjection?1:0,p->WBuffer?1:0,p->Degenerate?1:0);
        for(unsigned v=0;v<p->NumVertices && v<10;++v)std::fprintf(stderr," (%d,%d z%d w%d)",p->Vertices[v]->FinalPosition[0],p->Vertices[v]->FinalPosition[1],p->FinalZ[v],p->FinalW[v]);
        std::fprintf(stderr,"\n");
        // Second line: each vertex's final colour (6-bit r,g,b x 512) and texture coordinates (1/16 texel).
        std::fprintf(stderr,"DEV_POLY_VTX %u",i);
        for(unsigned v=0;v<p->NumVertices && v<10;++v){const melonDS::Vertex* x=p->Vertices[v];
            std::fprintf(stderr," (c%d/%d/%d t%d/%d)",x->FinalColor[0],x->FinalColor[1],x->FinalColor[2],x->TexCoords[0],x->TexCoords[1]);}
        std::fprintf(stderr,"\n");
    }
}
// ---- widescreen battle backdrop (IVALICE_DEV_WIDE_BACKDROP=1, see dev_geometry.h) ----
// The battle background is screen-space 3D: opaque untextured bands with a
// vertical colour gradient, plus (some maps) a translucent tiled texture,
// emitted exactly over the DS 256-pixel view at the far depth. Pieces that
// touch an old edge are stretched to the widened edge: band colours are kept
// (only when equal on both sides of a row, i.e. a pure vertical gradient),
// textured pieces keep 1 texel per pixel by extending their texture coordinate
// and repeating the texture horizontally. Presentation only.
constexpr int32_t screen_layer_depth=16600000; // v0.4: whole-screen layers just in front of the far plane (see below)
constexpr int32_t backdrop_depth=16760000; // far-plane backdrop pieces ~16.77M; drifting clouds ~16.6M and distant terrain tiles ~16.1-16.35M stay as drawn
static int backdrop_mode=-1;
static uint64_t backdrop_ids[2];static uint32_t backdrop_clear_id;
static int backdrop_on(){
    if(backdrop_mode<0){const char* t=std::getenv("IVALICE_DEV_WIDE_BACKDROP");backdrop_mode=t && t[0]=='1' && !t[1];
        if(backdrop_mode)std::fprintf(stderr,"DEV_WIDE_BACKDROP on\n");}
    return backdrop_mode;
}
static unsigned long long backdrop_widened,backdrop_refused;
static bool screen_layer_widened; // v0.4: a whole-screen layer nearer than the far plane was widened (the intro shaft)
static void widen_backdrop(){
    backdrop_ids[0]=backdrop_ids[1]=0;screen_layer_widened=false;
    if(!backdrop_on() && !spell_wings.enabled())return;
    auto& gpu=device();
    const int width=static_cast<int>(gpu.GetRenderWidth()),extra=(width-256)/2;
    if(extra<=0)return;
    backdrop_clear_id=(gpu.RenderClearAttr1>>24)&63u;
    if(!backdrop_on())return;
    static std::array<melonDS::Vertex*,512> moved;unsigned moved_n=0;
    const bool spell_pair=spell_wings.enabled() && dev_wide_effect::SpellWings::pair_present(gpu,extra);
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection || p->Type)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<4;++v)z=std::min(z,p->FinalZ[v]);
        if(z<screen_layer_depth)continue;
        if(spell_pair && dev_wide_effect::SpellWings::is_layer(*p,extra))continue; // the spell pair (Gravity Flux etc.): its strips extend it
        int x0=INT32_MAX,x1=INT32_MIN,y0=INT32_MAX,y1=INT32_MIN;
        for(unsigned v=0;v<4;++v){const melonDS::Vertex* q=p->Vertices[v];
            x0=std::min(x0,q->FinalPosition[0]);x1=std::max(x1,q->FinalPosition[0]);y0=std::min(y0,q->FinalPosition[1]);y1=std::max(y1,q->FinalPosition[1]);}
        // The game's quads run from DS x 0 to 255 (the last column stays uncovered on the DS) or 256.
        const bool left=x0==extra,right=x1==extra+255 || x1==extra+256;
        if(!left && !right)continue;
        // v0.4: nearer than the far plane only a whole-screen layer (both old edges,
        // full height) widens: the intro's falling shaft (16.65M, 966-75 dump 12000).
        // Drifting clouds and distant tiles at that depth stay as drawn.
        if(z<backdrop_depth && !(left && right && y0<=0 && y1>=191))continue;
        // Axis-aligned rectangle: corner [row][column].
        melonDS::Vertex* c[2][2]{};bool ok=x1>x0 && y1>y0;
        for(unsigned v=0;v<4 && ok;++v){melonDS::Vertex* q=p->Vertices[v];
            const int cx=q->FinalPosition[0]==x0?0:q->FinalPosition[0]==x1?1:-1,cy=q->FinalPosition[1]==y0?0:q->FinalPosition[1]==y1?1:-1;
            if(cx<0 || cy<0 || c[cy][cx])ok=false;else c[cy][cx]=q;}
        // Same colour across each row (vertical gradient only).
        for(unsigned r=0;r<2 && ok;++r)for(unsigned k=0;k<3;++k)ok&=c[r][0]->FinalColor[k]==c[r][1]->FinalColor[k];
        const bool textured=((p->TexParam>>26)&7u)!=0;
        const int n=x1-x0,nx0=left?0:x0,nx1=right?width:x1,m=nx1-nx0;
        int s0=0,s1=0;
        if(ok && textured){
            // s constant down each column, t constant along each row.
            ok=c[0][0]->TexCoords[1]==c[0][1]->TexCoords[1] && c[1][0]->TexCoords[1]==c[1][1]->TexCoords[1]
               && c[0][0]->TexCoords[0]==c[1][0]->TexCoords[0] && c[0][1]->TexCoords[0]==c[1][1]->TexCoords[0];
            const int a0=c[0][0]->TexCoords[0],a1=c[0][1]->TexCoords[0];
            // The renderer's linear (equal-w) span interpolation and texel index.
            auto texel=[](int y0,int y1,int x,int xdiff){
                const int64_t v=y0==y1?y0:y0<y1?y0+int64_t(y1-y0)*x/xdiff:y1+int64_t(y0-y1)*(xdiff-x)/xdiff;return v>>4;};
            auto same=[&](int b0,int b1){for(int k=0;k<n;++k)if(texel(a0,a1,k,n)!=texel(b0,b1,k+(x0-nx0),m))return false;return true;};
            if(ok && left && right && (a1-a0)%n==0){
                const int ds=(a1-a0)/n;s0=a0-ds*(x0-nx0);s1=a1+ds*(nx1-x1);
            }else if(ok && left && right){
                // v0.4: a slope that is not a whole number per pixel (the shaft: 4096 over
                // 255 px): extend both ends at the game's slope and pick the nearest pair
                // whose texels match on every original pixel.
                const double slope=double(a1-a0)/n;bool found=false;
                const int i0=static_cast<int>(std::lround(a0-slope*(x0-nx0))),i1=static_cast<int>(std::lround(a1+slope*(nx1-x1)));
                for(int d0=-16;d0<=16 && !found;++d0)for(int d1=-16;d1<=16 && !found;++d1)
                    if(same(i0+d0,i1+d1)){found=true;s0=i0+d0;s1=i1+d1;}
                ok=found;
            }else if(ok){
                // One side moves: keep the game's own slope (e.g. 128 texels squeezed into 127 px)
                // and pick the nearest end value whose texels match on every original pixel.
                const double slope=double(a1-a0)/n;bool found=false;
                const int ideal=left?int(a0-slope*(x0-nx0)+(a0-slope*(x0-nx0)<0?-0.5:0.5)):int(a1+slope*(nx1-x1)+0.5);
                for(int d=0;d<=32 && !found;++d)for(int sign=1;sign>=-1 && !found;sign-=2){
                    const int v=ideal+sign*d;
                    if(left?same(v,a1):same(a0,v)){found=true;s0=left?v:a0;s1=left?a1:v;}
                    if(!d)break;
                }
                ok=found;
            }
            ok=ok && s0>=INT16_MIN && s0<=INT16_MAX && s1>=INT16_MIN && s1<=INT16_MAX;
        }
        if(!ok){++backdrop_refused;continue;}
        auto move=[&](melonDS::Vertex* q,int nx,int s){
            if(std::find(moved.begin(),moved.begin()+moved_n,q)!=moved.begin()+moved_n)return;
            if(moved_n<moved.size())moved[moved_n++]=q;
            const int d=nx-q->FinalPosition[0];q->FinalPosition[0]=nx;q->HiresPosition[0]+=d*16;
            if(textured)q->TexCoords[0]=static_cast<int16_t>(s);
        };
        if(left){move(c[0][0],0,s0);move(c[1][0],0,s0);}
        if(right){move(c[0][1],width,s1);move(c[1][1],width,s1);}
        if(p->XTop==x0 && left)p->XTop=0;else if(p->XTop==x1 && right)p->XTop=width;
        if(p->XBottom==x0 && left)p->XBottom=0;else if(p->XBottom==x1 && right)p->XBottom=width;
        if(textured)p->TexParam|=1u<<16; // repeat in s (the game tiles these textures side by side)
        backdrop_ids[p->Translucent?1:0]|=1ull<<((p->Attr>>24)&63u);
        if(z<backdrop_depth)screen_layer_widened=true;
        ++backdrop_widened;
    }
}
// Box of a polygon in middle-256 coordinates (dev_ui::Card convention).
static dev_ui::Card middle_box(const melonDS::Polygon* p,int extra){
    dev_ui::Card c{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};
    for(unsigned v=0;v<p->NumVertices;++v){
        const int x=p->Vertices[v]->FinalPosition[0]-extra,y=p->Vertices[v]->FinalPosition[1];
        c.x0=std::min(c.x0,x);c.x1=std::max(c.x1,x-1);c.y0=std::min(c.y0,y);c.y1=std::max(c.y1,y-1);
    }
    return c;
}
// The area map frame's texture (TexParam, palette) when both side borders are present.
static bool menu_frame(uint32_t& tex,uint32_t& pal){
    auto& gpu=device();
    const int extra=static_cast<int>(gpu.GetRenderWidth()-256u)/2;
    if(extra<=0)return false;
    // Two passes: the game emits the right border before the left one (961-83).
    bool left=false;
    for(unsigned i=0;i<gpu.RenderNumPolygons && !left;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection)continue;
        if(dev_ui::frame_border(middle_box(p,extra),false)){left=true;tex=p->TexParam;pal=p->TexPalette;}
    }
    if(!left)return false;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection || p->TexParam!=tex || p->TexPalette!=pal)continue;
        if(dev_ui::frame_border(middle_box(p,extra),true))return true;
    }
    return false;
}
// Menu backdrop (ws6, save page): a plain untextured quad over exactly the old
// 4:3 width with one colour per row (vertical gradient only), at screen-card
// depth. Returns the rows it covers, 0 if the polygon is not one.
static int menu_backdrop_rows(const melonDS::Polygon* p,int extra){
    if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection || ((p->TexParam>>26)&7u)!=0)return 0;
    const dev_ui::Card c=middle_box(p,extra);
    if(c.x0!=0 || (c.x1!=254 && c.x1!=255) || c.y1-c.y0+1<48)return 0;
    for(unsigned v=0;v<4;++v)for(unsigned w=0;w<4;++w){
        const melonDS::Vertex* a=p->Vertices[v];const melonDS::Vertex* b=p->Vertices[w];
        if(a->FinalPosition[1]==b->FinalPosition[1] && !std::equal(a->FinalColor,a->FinalColor+3,b->FinalColor))return 0;
    }
    return c.y1-c.y0+1;
}
static bool menu_seen; // a menu frame or menu backdrop was found in the list swapped in at this VBlank
// Menu backdrop quads stretched this VBlank: not screen cards for the edge mover (as one
// full-screen "bar" they kept every card on the save page in place, 961-87 trace).
static std::array<const melonDS::Polygon*,8> menu_backdrop_polys;static unsigned menu_backdrop_count;
static bool menu_backdrop(int extra){
    auto& gpu=device();int rows=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i)rows+=menu_backdrop_rows(gpu.RenderPolygonRAM[i],extra);
    return rows>=150;
}
// Stretch the menu backdrop quads to the 16:9 edges (colours kept: vertical gradient).
static void widen_menu_backdrop(int extra){
    menu_backdrop_count=0;
    if(!menu_backdrop(extra))return;
    menu_seen=true;
    auto& gpu=device();const int width=static_cast<int>(gpu.GetRenderWidth());
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(!menu_backdrop_rows(p,extra))continue;
        if(menu_backdrop_count<menu_backdrop_polys.size())menu_backdrop_polys[menu_backdrop_count++]=p;
        for(unsigned v=0;v<4;++v){
            melonDS::Vertex* q=p->Vertices[v];const int x=q->FinalPosition[0];
            const int nx=x==extra?0:(x==extra+255 || x==extra+256)?width:x;
            q->FinalPosition[0]=nx;q->HiresPosition[0]+=(nx-x)*16;
        }
        p->XTop=p->Vertices[p->VTop]->FinalPosition[0];p->XBottom=p->Vertices[p->VBottom]->FinalPosition[0];
    }
}
// Area map at the world map's edge: extend the flat parchment fill quad(s) to the
// 16:9 edges (dev_ui::menu_fill). Runs every frame the map frame is present, like
// the menu backdrop, so the width gate sees the strips covered. Presentation only.
static unsigned menu_fill_frames;
static std::array<melonDS::Polygon,8*dev_ui::panel_copies_max+1> area_fill_poly;static std::array<melonDS::Vertex,4*(8*dev_ui::panel_copies_max+1)> area_fill_vtx;
static unsigned area_fill_base,area_fill_count; // v0.4: panel copies appended to this frame's list (removed at the next VBlank)
static unsigned overworld_frames; // v0.4: frames whose overworld map was moved to fill the 16:9 view
static unsigned world_dial_frames; // v0.4.3: frames whose world-map dial moved with the 16:9 edge (move_world_dial)
static int world_dial_state;
extern "C" int dev_geometry_shifted_dial(void){return world_dial_state;}
static unsigned area_panel_frames; // v0.4: frames whose area-map location panel was re-laid (restyle_area_map)
static unsigned config_frames;     // v0.4.0: frames whose Config help box was re-laid (restyle_config)
static unsigned save_text_frames;  // v0.4.0: frames whose Save/Load page text was set at DS spacing (save_page_text)
static unsigned save_header_frames; // v0.4.0: frames whose Save/Load header bar spans the 16:9 width (restyle_save_header)
static void widen_menu_fill(int extra,melonDS::Polygon* only=nullptr){
    auto& gpu=device();const int width=static_cast<int>(gpu.GetRenderWidth());bool any=false;
    for(unsigned i=0;i<(only?1u:gpu.RenderNumPolygons);++i){
        melonDS::Polygon* p=only?only:gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection || !((p->TexParam>>26)&7u))continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<4;++v)z=std::min(z,p->FinalZ[v]);
        if(z<8000000 || z>=13700000)continue; // behind the map frame (~8.3M), nearer than battle terrain
        int umin=INT32_MAX,umax=INT32_MIN,xmin=INT32_MAX,xmax=INT32_MIN;
        for(unsigned v=0;v<4;++v){const melonDS::Vertex* q=p->Vertices[v];
            umin=std::min<int>(umin,q->TexCoords[0]);umax=std::max<int>(umax,q->TexCoords[0]);
            xmin=std::min(xmin,q->FinalPosition[0]);xmax=std::max(xmax,q->FinalPosition[0]);}
        if(!dev_ui::menu_fill(middle_box(p,extra),(umax-umin+15)/16,extra))continue;
        for(unsigned v=0;v<4;++v){melonDS::Vertex* q=p->Vertices[v];const int x=q->FinalPosition[0];
            const int nx=x==xmin?0:x==xmax?width:x;q->FinalPosition[0]=nx;q->HiresPosition[0]+=(nx-x)*16;}
        p->XTop=p->Vertices[p->VTop]->FinalPosition[0];p->XBottom=p->Vertices[p->VBottom]->FinalPosition[0];
        any=true;
    }
    menu_fill_frames+=any;
}
extern "C" unsigned dev_geometry_stage_cards(){
    auto& gpu=device();unsigned n=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;int x0=INT32_MAX,x1=INT32_MIN;
        for(unsigned v=0;v<p->NumVertices;++v){z=std::min(z,p->FinalZ[v]);x0=std::min(x0,p->Vertices[v]->FinalPosition[0]);x1=std::max(x1,p->Vertices[v]->FinalPosition[0]);}
        n+=z<3000000 && x1-x0>=64;
    }
    return n;
}
extern "C" unsigned dev_geometry_wide_scene(){
    constexpr int32_t world_depth=13700000; // battle terrain >= ~13.7M; screen cards and the area map are nearer
    auto& gpu=device();unsigned n=0;
    const int extra=static_cast<int>(gpu.GetRenderWidth()-256u)/2;
    dev_ui::WorldMapLayers map;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        n+=z>=world_depth && z<backdrop_depth;
        if(!n && extra>0 && p->TexParam==0x2ee00000u && p->NumVertices==4 && !p->PerspectiveProjection){
            int u0=INT32_MAX,u1=INT32_MIN;
            for(unsigned v=0;v<4;++v){
                const int u=p->Vertices[v]->TexCoords[0];
                u0=std::min(u0,u);u1=std::max(u1,u);
            }
            if(map.observe(middle_box(p,extra),z,p->TexPalette,u0,u1,extra))return 1;
        }
    }
    uint32_t tex=0,pal=0;
    if(n)return n;
    return (menu_seen || menu_frame(tex,pal) || (extra>0 && menu_backdrop(extra)))?1u:0u;
}
// Area map frame to the 16:9 edges (dev_ui::frame_piece), each vertex once.
static bool widen_menu_frame(int extra){
    uint32_t tex=0,pal=0;
    if(!menu_frame(tex,pal))return false;
    menu_seen=true;
    auto& gpu=device();
    static std::array<melonDS::Vertex*,256> moved;unsigned moved_n=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->TexParam!=tex || p->TexPalette!=pal)continue;
        const dev_ui::Card c=middle_box(p,extra);
        const dev_ui::FramePiece kind=dev_ui::frame_piece(c);
        if(kind==dev_ui::FramePiece::none)continue;
        const int left_end=c.x0+extra,right_end=c.x1+1+extra;
        for(unsigned v=0;v<4;++v){
            melonDS::Vertex* q=p->Vertices[v];
            if(std::find(moved.begin(),moved.begin()+moved_n,q)!=moved.begin()+moved_n)continue;
            if(moved_n<moved.size())moved[moved_n++]=q;
            const int x=q->FinalPosition[0],nx=dev_ui::frame_vertex_x(kind,x,left_end,right_end,extra);
            q->FinalPosition[0]=nx;q->HiresPosition[0]+=(nx-x)*16;
        }
    }
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){ // edge x of the top/bottom vertex follows its vertex
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->TexParam!=tex || p->TexPalette!=pal)continue;
        p->XTop=p->Vertices[p->VTop]->FinalPosition[0];p->XBottom=p->Vertices[p->VBottom]->FinalPosition[0];
    }
    return true;
}
extern "C" int dev_geometry_backdrop_enabled(){return backdrop_on() || spell_wings.enabled();}
extern "C" int dev_geometry_wide_effect_active(){return spell_wings.active();}
extern "C" int dev_geometry_screen_layer_active(){return screen_layer_widened;}
extern "C" void dev_geometry_backdrop_ids(uint64_t* opaque,uint64_t* translucent,uint32_t* clear_id){
    *opaque=backdrop_ids[0];*translucent=backdrop_ids[1];*clear_id=backdrop_clear_id;
    spell_wings.coverage_ids(*opaque, *translucent);
}
extern "C" void dev_geometry_backdrop_report(){
    if(spell_wings.enabled())std::fprintf(stderr,"DEV_WIDE_EFFECTS paired_frames=%llu\n",spell_wings.widened_frames());
    if(backdrop_mode>0)std::fprintf(stderr,"DEV_WIDE_BACKDROP widened=%llu refused=%llu\n",backdrop_widened,backdrop_refused);
    if(menu_fill_frames)std::fprintf(stderr,"DEV_WIDE_MENU_FILL frames=%u\n",menu_fill_frames);
    if(overworld_frames)std::fprintf(stderr,"DEV_WIDE_OVERWORLD frames=%u\n",overworld_frames);
    if(world_dial_frames)std::fprintf(stderr,"DEV_WIDE_WORLD_DIAL frames=%u\n",world_dial_frames);
    if(area_panel_frames)std::fprintf(stderr,"DEV_WIDE_AREA_PANEL frames=%u\n",area_panel_frames);
    if(config_frames)std::fprintf(stderr,"DEV_WIDE_CONFIG frames=%u\n",config_frames);
    if(save_text_frames)std::fprintf(stderr,"DEV_WIDE_SAVE_TEXT frames=%u\n",save_text_frames);
    if(save_header_frames)std::fprintf(stderr,"DEV_WIDE_SAVE_HEADER frames=%u\n",save_header_frames);
}
extern "C" const uint32_t* dev_geometry_wide_attributes(int y){return device().GetAttrLine(y);}
// ---- v0.4 area map: region badge and location panel (owner brief 2026-11-30) ----
// Presentation only, on the polygon list after the edge move, only while the area
// map's frame is widened. Layout rules: dev_ui::region_badge / dev_ui::flow_panel.
static void move_poly(melonDS::Polygon* p,int dx,int dy);
// Move a set of polygons, each shared vertex once.
static void move_poly_list(melonDS::Polygon* const* ps,unsigned n,int dx,int dy){
    static std::array<melonDS::Vertex*,512> done;unsigned dn=0;
    for(unsigned k=0;k<n;++k){melonDS::Polygon* p=ps[k];
        for(unsigned v=0;v<p->NumVertices;++v){melonDS::Vertex* q=p->Vertices[v];
            if(std::find(done.begin(),done.begin()+dn,q)!=done.begin()+dn)continue;
            if(dn<done.size())done[dn++]=q;
            q->FinalPosition[0]+=dx;q->HiresPosition[0]+=dx*16;q->FinalPosition[1]+=dy;q->HiresPosition[1]+=dy*16;}
        p->XTop+=dx;p->XBottom+=dx;p->YTop+=dy;p->YBottom+=dy;}
}
static void move_poly(melonDS::Polygon* p,int dx,int dy){
    for(unsigned v=0;v<p->NumVertices;++v){melonDS::Vertex* q=p->Vertices[v];
        q->FinalPosition[0]+=dx;q->HiresPosition[0]+=dx*16;q->FinalPosition[1]+=dy;q->HiresPosition[1]+=dy*16;}
    p->XTop+=dx;p->XBottom+=dx;p->YTop+=dy;p->YBottom+=dy;
}
// A character cell: one 16x16 quad from a 2-bit, 16-texel-wide strip of rendered characters.
static bool glyph_cell(const melonDS::Polygon* p,const dev_ui::Card& c){
    const int w=c.x1-c.x0+1,h=c.y1-c.y0+1;
    return p->NumVertices==4 && !p->Degenerate && (w==15 || w==16) && h==16 && ((p->TexParam>>26)&7u)==2u && ((p->TexParam>>20)&7u)==1u;
}
// Rightmost inked column of a character cell (-1 = blank). 2 bits per texel, 4 texels per byte, low bits first.
static int glyph_ink_right(const melonDS::Polygon* p,const uint8_t* tex){
    int t=INT32_MAX;for(unsigned v=0;v<4;++v)t=std::min<int>(t,p->Vertices[v]->TexCoords[1]);
    const uint32_t base=(p->TexParam&0xFFFFu)*8u+static_cast<uint32_t>(std::max(0,t>>4))*4u;
    int right=-1;
    for(uint32_t row=0;row<16;++row)for(int col=0;col<16;++col)
        if((tex[(base+row*4u+static_cast<uint32_t>(col/4))&0x7FFFFu]>>((col%4)*2))&3u)right=std::max(right,col);
    return right;
}
// A blank cell (a space): all 64 bytes of its 16 rows are colour 0.
static bool glyph_blank(const melonDS::Polygon* p,const uint8_t* tex){
    int t=INT32_MAX;for(unsigned v=0;v<4;++v)t=std::min<int>(t,p->Vertices[v]->TexCoords[1]);
    const uint32_t base=(p->TexParam&0xFFFFu)*8u+static_cast<uint32_t>(std::max(0,t>>4))*4u;
    for(uint32_t k=0;k<64;++k)if(tex[(base+k)&0x7FFFFu])return false;
    return true;
}
// Set a character cell down with its top-left at (x, y) (middle-256 x), exactly
// dev_ui::panel_cell wide: its left vertices at x, its right vertices 16 px on.
static void place_cell(melonDS::Polygon* p,int x,int y,int extra){
    int xmin=INT32_MAX,ymin=INT32_MAX;
    for(unsigned v=0;v<p->NumVertices;++v){xmin=std::min(xmin,p->Vertices[v]->FinalPosition[0]);ymin=std::min(ymin,p->Vertices[v]->FinalPosition[1]);}
    for(unsigned v=0;v<p->NumVertices;++v){melonDS::Vertex* q=p->Vertices[v];
        const int nx=x+extra+(q->FinalPosition[0]==xmin?0:dev_ui::panel_cell),dy=y-ymin;
        q->HiresPosition[0]+=(nx-q->FinalPosition[0])*16;q->FinalPosition[0]=nx;
        q->HiresPosition[1]+=dy*16;q->FinalPosition[1]+=dy;}
    p->XTop=p->Vertices[p->VTop]->FinalPosition[0];p->XBottom=p->Vertices[p->VBottom]->FinalPosition[0];
    p->YTop=p->Vertices[p->VTop]->FinalPosition[1];p->YBottom=p->Vertices[p->VBottom]->FinalPosition[1];
}
// `ftex`/`fpal`: the frame's texture, found before the frame was widened (its borders are then off the old edges).
static void restyle_area_map(int extra,uint32_t ftex,uint32_t fpal){
    auto& gpu=device();
    // Region badge: with the frame's corner, once (the blue ring is two identical
    // translucent layers in the game itself; both move together). Owner: a small inset,
    // so the ring (which starts 2 px left of the DS edge) is whole in 16:9, and the region
    // name on clear parchment beside the ring and below the frame's top bar.
    {
        static std::array<melonDS::Polygon*,64> art,letters;unsigned an=0,ln=0;
        for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
            melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
            if(p->Degenerate || !p->NumVertices)continue;
            int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
            const dev_ui::Card c=middle_box(p,extra);
            const bool letter=((p->TexParam>>26)&7u)==2u && ((p->TexParam>>20)&7u)==1u; // 2-bit, 16-texel-wide character strip
            // The region name's letters: the whole top row at badge depth, however long the
            // name ("The Bisga Greenlands" runs past x 80).
            if(letter && dev_ui::region_name_letter(c,z)){if(ln<letters.size())letters[ln++]=p;continue;}
            if(!letter && dev_ui::region_badge(c,z) && an<art.size())art[an++]=p;
        }
        unsigned found_by_depth=an;
        if(an){ // the badge's own layers the depth window missed (dev_ui::inside_badge): they move with it
            dev_ui::Card box{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};
            for(unsigned k=0;k<an;++k){const dev_ui::Card c=middle_box(art[k],extra);
                box.x0=std::min(box.x0,c.x0);box.y0=std::min(box.y0,c.y0);box.x1=std::max(box.x1,c.x1);box.y1=std::max(box.y1,c.y1);}
            const unsigned found=an;found_by_depth=an;
            for(unsigned i=0;i<gpu.RenderNumPolygons && an<art.size();++i){
                melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
                if(p->Degenerate || !p->NumVertices || (p->TexParam==ftex && p->TexPalette==fpal))continue; // not the frame
                if(((p->TexParam>>26)&7u)==2u && ((p->TexParam>>20)&7u)==1u)continue;                    // not a letter
                if(std::find(art.begin(),art.begin()+found,p)!=art.begin()+found)continue;
                int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
                if(dev_ui::inside_badge(middle_box(p,extra),z,box))art[an++]=p;
            }
        }
        int art_left=INT32_MAX,art_right=INT32_MIN,letter_left=INT32_MAX;
        for(unsigned k=0;k<found_by_depth;++k){const dev_ui::Card c=middle_box(art[k],extra); // placed by the depth pieces only
            if(c.x0>-10)art_left=std::min(art_left,c.x0); // the ring and picture (the backing discs run past the DS edge by design)
            art_right=std::max(art_right,c.x1);}
        for(unsigned k=0;k<ln;++k)letter_left=std::min(letter_left,middle_box(letters[k],extra).x0);
        // Inset: the ring's left edge 2 px inside the 16:9 edge (it was 2 px outside the DS edge).
        const int art_dx=an && art_left!=INT32_MAX?(-extra+dev_ui::badge_inset)-art_left:-extra;
        move_poly_list(art.data(),an,art_dx,0); // pieces drawn as strips share vertices: each moves once
        if(ln){const int ring_right=an?art_right+art_dx:-extra;
            move_poly_list(letters.data(),ln,ring_right+dev_ui::badge_name_gap-letter_left,dev_ui::badge_name_drop);}
    }
    // Location panel: its parchment pieces end at the bottom; their top row is the panel's.
    int top=INT32_MAX;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->TexParam!=ftex || p->TexPalette!=fpal)continue;
        const dev_ui::Card c=middle_box(p,extra);
        if(c.y1>=190 && c.y0>=100 && c.y1-c.y0+1>=40)top=std::min(top,c.y0);
    }
    if(top==INT32_MAX)return;
    constexpr int cap=256;
    static std::array<melonDS::Polygon*,cap> name,desc;static std::array<dev_ui::PanelGlyph,cap> name_g,desc_g;
    int nn=0,nd=0;
    static std::array<uint8_t,512*1024> tex;bool tex_read=false;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        const dev_ui::Card c=middle_box(p,extra);
        if(!glyph_cell(p,c))continue;
        if(c.y0>=top-16 && c.y0<=top-8 && nn<cap){name[static_cast<size_t>(nn)]=p;name_g[static_cast<size_t>(nn++)]={dev_ui::ds_cell_left(c.x0,c.x1),c.y0,false};}
        else if(c.y0>=top && c.y0<192 && nd<cap){
            if(!tex_read){nds_vram_copy_texture(tex.data());tex_read=true;}
            desc[static_cast<size_t>(nd)]=p;desc_g[static_cast<size_t>(nd++)]={dev_ui::ds_cell_left(c.x0,c.x1),c.y0,glyph_blank(p,tex.data())};
        }
    }
    if(!nd)return;
    // Reading order (rows, then columns).
    auto order=[](std::array<melonDS::Polygon*,cap>& ps,std::array<dev_ui::PanelGlyph,cap>& gs,int n){
        for(int a=1;a<n;++a)for(int b=a;b>0;--b){
            const auto& l=gs[static_cast<size_t>(b-1)];const auto& r=gs[static_cast<size_t>(b)];
            if(l.y<r.y || (l.y==r.y && l.x<=r.x))break;
            std::swap(gs[static_cast<size_t>(b-1)],gs[static_cast<size_t>(b)]);std::swap(ps[static_cast<size_t>(b-1)],ps[static_cast<size_t>(b)]);
        }
    };
    order(name,name_g,nn);order(desc,desc_g,nd);
    // A line's last character has no next cell to measure its advance from: take its ink
    // width plus the offset the other characters on this screen show (advance - ink edge).
    {
        std::array<int,32> seen{};int offset=2;
        for(int k=0;k+1<nd;++k){const auto& a=desc_g[static_cast<size_t>(k)];const auto& b=desc_g[static_cast<size_t>(k+1)];
            if(a.space || b.y!=a.y)continue;
            const int ink=glyph_ink_right(desc[static_cast<size_t>(k)],tex.data()),d=b.x-a.x-ink;
            if(ink>=0 && d>=0 && d<32)++seen[static_cast<size_t>(d)];}
        for(int d=0,best=0;d<32;++d)if(seen[static_cast<size_t>(d)]>best){best=seen[static_cast<size_t>(d)];offset=d;}
        for(int k=0;k<nd;++k){auto& a=desc_g[static_cast<size_t>(k)];
            if(a.space || (k+1<nd && desc_g[static_cast<size_t>(k+1)].y==a.y))continue;
            const int ink=glyph_ink_right(desc[static_cast<size_t>(k)],tex.data());if(ink>=0){a.adv=ink+offset;a.mark=ink<=2;}} // a mark is 1 px plus its 1-px shadow
        if(nn){const int ink=glyph_ink_right(name[static_cast<size_t>(nn-1)],tex.data());if(ink>=0)name_g[static_cast<size_t>(nn-1)].adv=ink+offset;}
    }
    int origin=INT32_MAX;for(int k=0;k<nd;++k)origin=std::min(origin,desc_g[static_cast<size_t>(k)].x);
    static std::array<std::array<int,2>,cap> name_at,desc_at;
    const dev_ui::PanelFlow f=dev_ui::flow_panel(name_g.data(),nn,desc_g.data(),nd,origin-extra,240+extra,top,name_at,desc_at);
    const int grow=f.grow*dev_ui::panel_line_pitch;
    // The location keeps the game's own name ink (light with a dark edge, like the region
    // name over the map): the emphasis the owner asked for, in the game's colours.
    // Each cell is set down at its new origin exactly 16 px wide (dev_ui::ds_cell_left: cells
    // right of the centre arrive 1 px left, and 15 wide when they cross it), so every letter
    // keeps the DS spacing to its neighbours.
    for(int k=0;k<nn;++k){const size_t u=static_cast<size_t>(k);place_cell(name[u],name_at[u][0],name_at[u][1],extra);}
    for(int k=0;k<nd;++k){const size_t u=static_cast<size_t>(k);place_cell(desc[u],desc_at[u][0],desc_at[u][1],extra);}
    if(poly_dump_now){ // diagnostic: each panel cell's DS origin and where it went (wide x)
        auto log=[&](const char* kind,std::array<melonDS::Polygon*,cap>& ps,std::array<dev_ui::PanelGlyph,cap>& gs,int n){
            for(int k=0;k<n;++k){const melonDS::Polygon* p=ps[static_cast<size_t>(k)];int x0=INT32_MAX,x1=INT32_MIN,y0=INT32_MAX;
                for(unsigned v=0;v<p->NumVertices;++v){x0=std::min(x0,p->Vertices[v]->FinalPosition[0]);x1=std::max(x1,p->Vertices[v]->FinalPosition[0]);y0=std::min(y0,p->Vertices[v]->FinalPosition[1]);}
                std::fprintf(stderr,"DEV_AREA_GLYPH %s %d ds=%d,%d to=%d..%d,%d space=%d\n",kind,k,gs[static_cast<size_t>(k)].x,gs[static_cast<size_t>(k)].y,x0,x1,y0,gs[static_cast<size_t>(k)].space?1:0);}};
        log("name",name,name_g,nn);log("desc",desc,desc_g,nd);
    }
    // The separate name strip goes. For longer text the panel grows upward without
    // stretching: each parchment piece keeps its top rows (to panel_split) at the new top,
    // and an added copy draws the rest from panel_split-grow down to the bottom, so a
    // few plain middle rows are drawn twice and every row stays 1 texel per pixel.
    static std::array<melonDS::Polygon*,8> pieces;unsigned pn=0;
    // The picture (32x48) stays at the panel's top edge (owner: one continuous top border).
    melonDS::Polygon* picture=nullptr;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4)continue;
        const dev_ui::Card c=middle_box(p,extra);
        if(c.x1-c.x0+1==32 && c.y1-c.y0+1==48 && c.y0>=top && c.y0<=top+4)picture=p;}
    if(grow && picture)move_poly(picture,0,-grow);
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->TexParam!=ftex || p->TexPalette!=fpal)continue;
        const dev_ui::Card c=middle_box(p,extra);
        if(c.y1==top-1 && c.y1-c.y0+1>=8 && c.y1-c.y0+1<=14){p->Degenerate=true;continue;}
        if(grow && c.y1>=190 && c.y0==top && pn<pieces.size())pieces[pn++]=p;
    }
    // The copies that fill the grown panel (dev_ui::panel_copies; one for up to 2 rows).
    std::array<dev_ui::PanelCopy,dev_ui::panel_copies_max> copies{};int cn=0;
    if(grow && pn){int height=0;for(unsigned k=0;k<pn;++k){const dev_ui::Card c=middle_box(pieces[k],extra);height=std::max(height,c.y1-top+1);}
        cn=dev_ui::panel_copies(height,grow,copies.data());}
    const bool can_add=!spell_wings.active() && !area_fill_count &&
                       gpu.RenderNumPolygons+pn*static_cast<unsigned>(cn)+1<=gpu.RenderPolygonRAM.size();
    if(can_add)area_fill_base=gpu.RenderNumPolygons;
    unsigned added=0;
    if(grow && pn && cn>0 && can_add){
        const int split=dev_ui::panel_split,new_top=top-grow;
        for(unsigned k=0;k<pn;++k)for(int ci=0;ci<cn;++ci){
            melonDS::Polygon* p=pieces[k];const dev_ui::PanelCopy& cp=copies[static_cast<size_t>(ci)];
            const unsigned slot=k*static_cast<unsigned>(cn)+static_cast<unsigned>(ci);
            melonDS::Polygon& b=area_fill_poly[slot];b=*p;
            for(unsigned v=0;v<4;++v){area_fill_vtx[slot*4+v]=*p->Vertices[v];b.Vertices[v]=&area_fill_vtx[slot*4+v];}
            // This copy: rows new_top+cp.y .. +cp.h, texture rows cp.tex .. cp.tex+cp.h (1 texel per pixel).
            for(unsigned v=0;v<4;++v){melonDS::Vertex& q=area_fill_vtx[slot*4+v];
                const bool upper_edge=q.FinalPosition[1]==top;
                const int h=q.FinalPosition[1]-top;               // this vertex's row in the DS piece
                const int y=new_top+cp.y+(upper_edge?0:cp.h),d=y-q.FinalPosition[1];
                q.FinalPosition[1]=y;q.HiresPosition[1]+=d*16;
                q.TexCoords[1]=static_cast<int16_t>(q.TexCoords[1]+((upper_edge?cp.tex:cp.tex+cp.h)-(upper_edge?0:h))*16);}
            b.YTop=b.Vertices[b.VTop]->FinalPosition[1];b.YBottom=b.Vertices[b.VBottom]->FinalPosition[1];
            gpu.RenderPolygonRAM[area_fill_base+slot]=&b;
        }
        // The originals: rows new_top .. new_top+split, texture rows 0 .. split (shared vertices once).
        static std::array<melonDS::Vertex*,32> done;unsigned dn=0;
        for(unsigned k=0;k<pn;++k){
            melonDS::Polygon* p=pieces[k];
            for(unsigned v=0;v<4;++v){melonDS::Vertex* q=p->Vertices[v];
                if(std::find(done.begin(),done.begin()+dn,q)!=done.begin()+dn)continue;
                if(dn<done.size())done[dn++]=q;
                if(q->FinalPosition[1]==top){q->FinalPosition[1]=new_top;q->HiresPosition[1]-=grow*16;}
                else{ // bottom vertex: was `h` rows below the top; now `split` rows below the new top
                    const int h=q->FinalPosition[1]-top,d=new_top+split-q->FinalPosition[1];
                    q->FinalPosition[1]+=d;q->HiresPosition[1]+=d*16;
                    q->TexCoords[1]=static_cast<int16_t>(q->TexCoords[1]-(h-split)*16);}
            }
            p->YTop=p->Vertices[p->VTop]->FinalPosition[1];p->YBottom=p->Vertices[p->VBottom]->FinalPosition[1];
        }
        added=pn*static_cast<unsigned>(cn);
    }
    // The separator between the location and a quest title: a 2x2 dot in the
    // description's darkest ink (its palette read from texture palette memory), an
    // untextured copy of a panel piece just in front of the parchment.
    if(f.sep && can_add && nd){
        static std::array<uint8_t,128*1024> pal;nds_vram_copy_texpal(pal.data());
        const uint32_t base=(static_cast<uint32_t>(desc[0]->TexPalette)<<3)&0x1FFFFu;
        int best=-1,best_l=INT32_MAX;uint16_t colour=0;
        for(int k=1;k<4;++k){const uint16_t c=static_cast<uint16_t>(pal[(base+2*k)&0x1FFFFu]|pal[(base+2*k+1)&0x1FFFFu]<<8);
            const int l=(c&31)*3+((c>>5)&31)*6+((c>>10)&31);if(l<best_l){best_l=l;best=k;colour=c;}}
        melonDS::Polygon* tpl=nullptr;
        for(unsigned i=0;i<area_fill_base && !tpl;++i){melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
            if(!p->Degenerate && p->NumVertices==4 && p->TexParam==ftex && p->TexPalette==fpal){const dev_ui::Card c=middle_box(p,extra);if(c.y1>=190 && c.x1-c.x0>100)tpl=p;}}
        if(best>0 && tpl){
            melonDS::Polygon& d=area_fill_poly[added];d=*tpl;
            const dev_ui::Card tc=middle_box(tpl,extra);
            const int x0=f.sep_x+extra,y0=f.sep_y+dev_ui::panel_sep_dy;
            for(unsigned v=0;v<4;++v){melonDS::Vertex& q=area_fill_vtx[added*4+v];q=*tpl->Vertices[v];d.Vertices[v]=&q;
                const int nx=q.FinalPosition[0]==tc.x0+extra?x0:x0+dev_ui::panel_sep_w,ny=q.FinalPosition[1]==tc.y0?y0:y0+dev_ui::panel_sep_w;
                q.HiresPosition[0]+=(nx-q.FinalPosition[0])*16;q.HiresPosition[1]+=(ny-q.FinalPosition[1])*16;q.FinalPosition[0]=nx;q.FinalPosition[1]=ny;
                const int r=colour&31,g=(colour>>5)&31,b=(colour>>10)&31;
                q.FinalColor[0]=(r<<4)|(r>>1);q.FinalColor[1]=(g<<4)|(g>>1);q.FinalColor[2]=(b<<4)|(b>>1);
                d.FinalZ[v]=std::max(0,tpl->FinalZ[v]-4096);}
            d.TexParam=0;
            d.XTop=d.Vertices[d.VTop]->FinalPosition[0];d.XBottom=d.Vertices[d.VBottom]->FinalPosition[0];
            d.YTop=d.Vertices[d.VTop]->FinalPosition[1];d.YBottom=d.Vertices[d.VBottom]->FinalPosition[1];
            gpu.RenderPolygonRAM[area_fill_base+added]=&d;++added;
        }
    }
    if(added){gpu.RenderNumPolygons=area_fill_base+added;area_fill_count=added;}
    ++area_panel_frames;
}
// ---- v0.4.0 System menu > Config page in 16:9 (rules: dev_ui_system.hpp) ----
// Presentation only, on the polygon list after the edge move, only while the map
// frame is widened. The help box spans the widened frame; its text rewraps.
static void restyle_config(int extra){
    auto& gpu=device();
    // 9-piece boxes: quads of one texture, palette and depth with a 6x6 corner piece at the top left.
    struct Group {uint32_t tex=0;uint32_t pal=0;int32_t z=0;dev_ui_system::Box box{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};unsigned count=0;bool corner=false;};
    static std::array<Group,64> groups;unsigned gn=0;
    auto min_z=[](const melonDS::Polygon* p){int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);return z;};
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection || !((p->TexParam>>26)&7u))continue;
        const int32_t z=min_z(p);if(z>=3000000)continue; // screen cards only (ui_layer_depth below)
        const dev_ui::Card c=middle_box(p,extra);
        unsigned g=0;while(g<gn && !(groups[g].tex==p->TexParam && groups[g].pal==p->TexPalette && groups[g].z==z))++g;
        if(g==gn){if(gn==groups.size())continue;groups[gn++]=Group{p->TexParam,p->TexPalette,z};}
        Group& G=groups[g];
        G.box.x0=std::min(G.box.x0,c.x0);G.box.y0=std::min(G.box.y0,c.y0);G.box.x1=std::max(G.box.x1,c.x1);G.box.y1=std::max(G.box.y1,c.y1);
        ++G.count;
        if(c.x1-c.x0+1==6 && c.y1-c.y0+1==6)G.corner=true;
    }
    const Group* help=nullptr;
    for(unsigned g=0;g<gn && !help;++g){const Group& H=groups[g];
        if(H.count!=9 || !H.corner || !dev_ui_system::help_box(H.box))continue;
        for(unsigned d=0;d<gn;++d){const Group& D=groups[d];
            if(d!=g && D.count==9 && D.corner && D.tex==H.tex && D.pal==H.pal && dev_ui_system::config_page(H.box,D.box)){help=&H;break;}}
    }
    if(!help)return;
    const dev_ui_system::Box old_box=help->box,new_box=dev_ui_system::wide_help_box(old_box,extra);
    // Text: character cells and inline icons (16x16) inside the box, in front of it.
    constexpr int cap=192;
    static std::array<melonDS::Polygon*,cap> polys;static std::array<dev_ui_system::Item,cap> items;int n=0;
    static std::array<bool,cap> glyph;
    static std::array<uint8_t,512*1024> tex;bool tex_read=false;
    for(unsigned i=0;i<gpu.RenderNumPolygons && n<cap;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || min_z(p)>=help->z)continue;
        const dev_ui::Card c=middle_box(p,extra);
        if(c.y0<old_box.y0 || c.y1>old_box.y1 || c.x0<old_box.x0 || c.x1>old_box.x1)continue;
        if((c.x1-c.x0+1!=15 && c.x1-c.x0+1!=16) || c.y1-c.y0+1!=16)return; // something else in the box: leave the page as drawn
        const bool g=glyph_cell(p,c);
        if(g && !tex_read){nds_vram_copy_texture(tex.data());tex_read=true;}
        polys[static_cast<size_t>(n)]=p;glyph[static_cast<size_t>(n)]=g;
        items[static_cast<size_t>(n++)]={dev_ui::ds_cell_left(c.x0,c.x1),c.y0,g?0:dev_ui::panel_cell,g && glyph_blank(p,tex.data())};
    }
    if(!n)return;
    for(int a=1;a<n;++a)for(int b=a;b>0;--b){ // reading order (rows, then columns)
        const auto& l=items[static_cast<size_t>(b-1)];const auto& r=items[static_cast<size_t>(b)];
        if(l.y<r.y || (l.y==r.y && l.x<=r.x))break;
        std::swap(items[static_cast<size_t>(b-1)],items[static_cast<size_t>(b)]);std::swap(polys[static_cast<size_t>(b-1)],polys[static_cast<size_t>(b)]);
        std::swap(glyph[static_cast<size_t>(b-1)],glyph[static_cast<size_t>(b)]);
    }
    // A row's last character: its ink width plus the letter offset this screen shows (as the area map).
    {
        std::array<int,32> seen{};int offset=2;
        for(int k=0;k+1<n;++k){const auto& a=items[static_cast<size_t>(k)];const auto& b=items[static_cast<size_t>(k+1)];
            if(a.blank || b.y!=a.y || !glyph[static_cast<size_t>(k)])continue;
            const int ink=glyph_ink_right(polys[static_cast<size_t>(k)],tex.data()),d=b.x-a.x-ink;
            if(ink>=0 && d>=0 && d<32)++seen[static_cast<size_t>(d)];}
        for(int d=0,best=0;d<32;++d)if(seen[static_cast<size_t>(d)]>best){best=seen[static_cast<size_t>(d)];offset=d;}
        for(int k=0;k<n;++k){auto& a=items[static_cast<size_t>(k)];
            if(!glyph[static_cast<size_t>(k)] || a.blank || (k+1<n && items[static_cast<size_t>(k+1)].y==a.y))continue;
            const int ink=glyph_ink_right(polys[static_cast<size_t>(k)],tex.data());if(ink>=0)a.end_adv=ink+offset;}
    }
    int first_x=INT32_MAX,first_y=INT32_MAX,second_y=INT32_MAX;
    for(int k=0;k<n;++k){first_x=std::min(first_x,items[static_cast<size_t>(k)].x);first_y=std::min(first_y,items[static_cast<size_t>(k)].y);}
    for(int k=0;k<n;++k)if(items[static_cast<size_t>(k)].y>first_y)second_y=std::min(second_y,items[static_cast<size_t>(k)].y);
    const int inset=first_x-old_box.x0,top_inset=first_y-old_box.y0,pitch=second_y!=INT32_MAX?second_y-first_y:dev_ui::panel_cell;
    static std::array<std::array<int,2>,cap> at;
    const dev_ui_system::Flow f=dev_ui_system::flow_help(items.data(),n,dev_ui_system::text_origin(new_box,inset),dev_ui_system::text_right(new_box,inset),
                                                         first_y,pitch,dev_ui_system::capacity(old_box,top_inset,pitch),at);
    if(!f.ok)return;
    // The box: left pieces to the new left edge, right pieces to the new right edge, middles between (each vertex once).
    {
        const int l0=old_box.x0+extra,r0=old_box.x1+1+extra,l1=new_box.x0+extra,r1=new_box.x1+1+extra;
        static std::array<melonDS::Vertex*,64> done;unsigned dn=0;
        for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
            melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
            if(p->Degenerate || p->NumVertices!=4 || p->TexParam!=help->tex || p->TexPalette!=help->pal || min_z(p)!=help->z)continue;
            for(unsigned v=0;v<4;++v){melonDS::Vertex* q=p->Vertices[v];
                if(std::find(done.begin(),done.begin()+dn,q)!=done.begin()+dn)continue;
                if(dn<done.size())done[dn++]=q;
                const int x=q->FinalPosition[0];
                const int nx=x==l0?l1:x==l0+6?l1+6:x==r0?r1:x==r0-6?r1-6:x;
                q->FinalPosition[0]=nx;q->HiresPosition[0]+=(nx-x)*16;}
            p->XTop=p->Vertices[p->VTop]->FinalPosition[0];p->XBottom=p->Vertices[p->VBottom]->FinalPosition[0];
        }
    }
    for(int k=0;k<n;++k){const size_t u=static_cast<size_t>(k);place_cell(polys[u],at[u][0],at[u][1],extra);}
    if(poly_dump_now){
        std::fprintf(stderr,"DEV_CONFIG_HELP box=%d..%d,%d..%d to=%d..%d rows=%d items=%d\n",old_box.x0,old_box.x1,old_box.y0,old_box.y1,new_box.x0,new_box.x1,f.rows,n);
        for(int k=0;k<n;++k){const size_t u=static_cast<size_t>(k);
            std::fprintf(stderr,"DEV_CONFIG_ITEM %d ds=%d,%d to=%d,%d blank=%d icon=%d\n",k,items[u].x,items[u].y,at[u][0],at[u][1],items[u].blank?1:0,glyph[u]?0:1);}
    }
    ++config_frames;
}
// ---- v0.4.0 Save / Load pages: text at its DS spacing ----
// The 16:9 renderer draws edges right of the screen centre 1 px left of their DS place,
// so a character cell crossing the centre arrives 15 px wide and loses a texel column
// ("Loadng data." for "Loading data.", 966-22 frame 2950; the DS shows the "i"). On the
// Save and Load pages (the menu backdrop is there) every character cell is set down at its
// DS origin, 16 px wide (dev_ui::ds_cell_left), as the area map and Config page do.
// Cells right of the centre all move 1 px right (back to the DS); the boxes stay as drawn.
// Runs before the edge move, so the cells still sit at their drawn places.
static void save_page_text(int extra){
    auto& gpu=device();bool any=false;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        const dev_ui::Card c=middle_box(p,extra);
        if(!glyph_cell(p,c) || c.x1<=128)continue; // cells left of the centre are exact; the rest keep their DS spacing to their neighbours
        place_cell(p,dev_ui::ds_cell_left(c.x0,c.x1),c.y0,extra);any=true;
    }
    save_text_frames+=any;
}
// Save / Load pages, owner choice A: the header bar spans the 16:9 width (dev_ui_system::header_bar).
// Its pieces are textured quads in the top rows (each at its own depth); their middles are a
// few texels the game spreads over the bar, so a wider bar stretches nothing. After the edge move.
static void restyle_save_header(int extra){ // counter save_header_frames is declared with config_frames
    auto& gpu=device();
    static std::array<melonDS::Polygon*,32> pieces;unsigned pn=0;
    dev_ui_system::Box bar{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection || !((p->TexParam>>26)&7u))continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<4;++v)z=std::min(z,p->FinalZ[v]);
        if(z>=3000000)continue;
        const dev_ui::Card c=middle_box(p,extra);
        if(glyph_cell(p,c) || c.y1>32 || c.x0<0 || c.x1>255)continue; // pieces inside the top rows (the bar's three rows start at 5, 13, 17)
        if(pn==pieces.size())return; // not a 9-piece bar
        pieces[pn++]=p;
        bar.x0=std::min(bar.x0,c.x0);bar.y0=std::min(bar.y0,c.y0);bar.x1=std::max(bar.x1,c.x1);bar.y1=std::max(bar.y1,c.y1);
    }
    if(pn<3 || !dev_ui_system::header_bar(bar))return;
    int cap=0;for(unsigned k=0;k<pn;++k){const dev_ui::Card c=middle_box(pieces[k],extra);if(c.x0==bar.x0)cap=c.x1-c.x0+1;}
    if(cap<=0 || cap>16)return;
    const dev_ui_system::Box wide=dev_ui_system::wide_help_box(bar,extra);
    const int l0=bar.x0+extra,r0=bar.x1+1+extra,l1=wide.x0+extra,r1=wide.x1+1+extra;
    static std::array<melonDS::Vertex*,128> done;unsigned dn=0;
    for(unsigned k=0;k<pn;++k){melonDS::Polygon* p=pieces[k];
        for(unsigned v=0;v<4;++v){melonDS::Vertex* q=p->Vertices[v];
            if(std::find(done.begin(),done.begin()+dn,q)!=done.begin()+dn)continue;
            if(dn<done.size())done[dn++]=q;
            const int x=q->FinalPosition[0];
            const int nx=x==l0?l1:x==l0+cap?l1+cap:x==r0?r1:x==r0-cap?r1-cap:x;
            q->FinalPosition[0]=nx;q->HiresPosition[0]+=(nx-x)*16;}
        p->XTop=p->Vertices[p->VTop]->FinalPosition[0];p->XBottom=p->Vertices[p->VBottom]->FinalPosition[0];}
    ++save_header_frames;
}
// ---- v0.4 region overworld: 16:9 camera limit (dev_ui::overworld_shift) ----
struct OverworldScene {
    int shift=0,ui_bottom=192;
    dev_ui::WorldMapLayers layers;
    melonDS::Polygon* map=nullptr;
    melonDS::Polygon* fill=nullptr;
    std::array<melonDS::Polygon*,256> polys{};unsigned n=0; // scene polygons (non-card and card)
};
static bool flat_fill(const melonDS::Polygon* p){ // one colour spread wide (a few texels over > 200 px)
    int u0=INT32_MAX,u1=INT32_MIN,x0=INT32_MAX,x1=INT32_MIN;
    for(unsigned v=0;v<p->NumVertices;++v){u0=std::min<int>(u0,p->Vertices[v]->TexCoords[0]);u1=std::max<int>(u1,p->Vertices[v]->TexCoords[0]);
        x0=std::min(x0,p->Vertices[v]->FinalPosition[0]);x1=std::max(x1,p->Vertices[v]->FinalPosition[0]);}
    return x1-x0>200 && (u1-u0)*4<(x1-x0)*16;
}
// The overworld's map: a 16-colour quad from a 512-texel-wide texture at 1 texel per pixel,
// at least 250x100, just in front of the backdrop (966-61 dumps: z 8.37M, texture 2ee00000).
static bool overworld_map(melonDS::Polygon* p,int extra,int& art_left,melonDS::Polygon*& fill,dev_ui::WorldMapLayers& layers){
    if(p->Degenerate || p->NumVertices!=4 || ((p->TexParam>>26)&7u)!=3u || ((p->TexParam>>20)&7u)!=6u)return false;
    int32_t z=INT32_MAX;for(unsigned v=0;v<4;++v)z=std::min(z,p->FinalZ[v]);
    if(z<8300000 || z>=8400000)return false;
    const dev_ui::Card c=middle_box(p,extra);
    if(c.x1-c.x0+1<250 || c.y1-c.y0+1<100)return false;
    int umin=INT32_MAX,umax=INT32_MIN,xmin=INT32_MAX,xmax=INT32_MIN,u_at_xmin=0;
    for(unsigned v=0;v<4;++v){const melonDS::Vertex* q=p->Vertices[v];
        umin=std::min<int>(umin,q->TexCoords[0]);umax=std::max<int>(umax,q->TexCoords[0]);
        if(q->FinalPosition[0]<xmin){xmin=q->FinalPosition[0];u_at_xmin=q->TexCoords[0];}xmax=std::max(xmax,q->FinalPosition[0]);}
    if(!p->PerspectiveProjection && dev_ui::world_map_fill(c,z,p->TexParam,umin,umax,extra))fill=p;
    // The dial also belongs at the edge when clipping rounds a texture span
    // just outside the camera's 1:1 tolerance. Leave the camera test intact.
    if(!p->PerspectiveProjection && p->TexParam==0x2ee00000u)
        layers.observe(c,z,p->TexPalette,umin,umax,extra);
    if(std::abs((umax-umin)-(xmax-xmin)*16)>16)return false;           // 1 texel per pixel
    art_left=xmin-extra-u_at_xmin/16;                                   // texture column 0, middle-256 x
    return true;
}
static void find_overworld(struct OverworldScene& ow,int extra){
    ow=OverworldScene{};
    auto& gpu=device();int art_left=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons && !(ow.map && ow.fill);++i){
        int left=0;
        if(overworld_map(gpu.RenderPolygonRAM[i],extra,left,ow.fill,ow.layers) && !ow.map){
            ow.map=gpu.RenderPolygonRAM[i];art_left=left;
        }
    }
    if(!ow.map)return;
    ow.shift=dev_ui::overworld_shift(art_left,extra);
    if(!ow.shift)return;
    // The description box (a wide card in the lower half) stays; the scene ends above it.
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        const dev_ui::Card c=middle_box(p,extra);
        if(z<3000000 && c.x1-c.x0+1>=200 && c.y0>=100)ow.ui_bottom=std::min(ow.ui_bottom,c.y0);}
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        const dev_ui::Card c=middle_box(p,extra);
        const bool scene_art=z>=7000000 && z<8400000 && !flat_fill(p);            // map, ribbon, highlights, player
        const bool scene_card=z<3000000 && c.y0>=18 && c.y1<ow.ui_bottom;          // markers, cursor, map labels
        if((scene_art || scene_card) && ow.n<ow.polys.size())ow.polys[ow.n++]=p;
    }
}
static bool overworld_member(const OverworldScene& ow,const melonDS::Polygon* p){
    return ow.shift && std::find(ow.polys.begin(),ow.polys.begin()+ow.n,p)!=ow.polys.begin()+ow.n;
}
// v0.4.3 world map: its dial (ring and dark face, dev_ui::world_dial_piece) moves with the 16:9 edge as one piece, so the
// window edge cuts it where the DS screen edge does (dev_ui::world_dial_dx). Presentation only; it has no taps.
static void move_world_dial(int extra,bool apply=true){
    auto& gpu=device();
    static std::array<melonDS::Polygon*,128> dial;unsigned n=0; // ring, face and up to two layers of a long name
    for(unsigned i=0;i<gpu.RenderNumPolygons && n<dial.size();++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        const bool letter=((p->TexParam>>26)&7u)==2u && ((p->TexParam>>20)&7u)==1u; // 2-bit, 16-texel-wide character strip
        if(dev_ui::world_dial_piece(middle_box(p,extra),z,letter))dial[n++]=p;
    }
    if(!n)return;
    if(!apply){world_dial_state=2;return;}
    move_poly_list(dial.data(),n,dev_ui::world_dial_dx(extra),0); // pieces drawn as strips share vertices: each moves once
    if(poly_dump_now)std::fprintf(stderr,"DEV_WORLD_DIAL pieces=%u dx=%d\n",n,dev_ui::world_dial_dx(extra));
    world_dial_state=1;
    ++world_dial_frames;
}
static std::array<DevUiGroup,32> ui_moved{};static unsigned ui_moved_count;
static void limit_overworld_camera(OverworldScene& ow,int extra){
    if(!ow.shift)return;
    auto& gpu=device();const int width=static_cast<int>(gpu.GetRenderWidth());
    move_poly_list(ow.polys.data(),ow.n,ow.shift,0);
    // A segment reaches further right with real art (1 texel per pixel), up to texture column `limit_u`.
    auto extend_right=[&](melonDS::Polygon* p,int limit_u)->int{ // returns the new right edge
        int xmax=INT32_MIN;for(unsigned v=0;v<4;++v)xmax=std::max(xmax,p->Vertices[v]->FinalPosition[0]);
        int umax=INT32_MIN;for(unsigned v=0;v<4;++v)if(p->Vertices[v]->FinalPosition[0]==xmax)umax=std::max<int>(umax,p->Vertices[v]->TexCoords[0]);
        const int add=std::max(0,std::min(width-xmax,limit_u-umax/16));
        if(add)for(unsigned v=0;v<4;++v){melonDS::Vertex* q=p->Vertices[v];
            if(q->FinalPosition[0]==xmax){q->FinalPosition[0]+=add;q->HiresPosition[0]+=add*16;q->TexCoords[0]=static_cast<int16_t>(q->TexCoords[0]+add*16);}}
        p->XTop=p->Vertices[p->VTop]->FinalPosition[0];p->XBottom=p->Vertices[p->VBottom]->FinalPosition[0];
        return xmax+add;
    };
    extend_right(ow.map,512);
    // The ribbon under the map: its last segment runs to its block's end, then the next block follows.
    melonDS::Polygon* last=nullptr;int last_right=INT32_MIN;
    for(unsigned k=0;k<ow.n;++k){melonDS::Polygon* p=ow.polys[k];
        if(p==ow.map || p->NumVertices!=4 || p->TexParam!=ow.map->TexParam)continue;
        const dev_ui::Card c=middle_box(p,extra);
        if(c.y0<140 || c.y1<185)continue;
        if(c.x1>last_right){last_right=c.x1;last=p;}}
    if(last){
        const int right=extend_right(last,512);
        if(right<width && !area_fill_count && !spell_wings.active() && gpu.RenderNumPolygons+1<=gpu.RenderPolygonRAM.size()){
            int tmin=INT32_MAX,umin=INT32_MAX;for(unsigned v=0;v<4;++v){tmin=std::min<int>(tmin,last->Vertices[v]->TexCoords[1]);umin=std::min<int>(umin,last->Vertices[v]->TexCoords[0]);}
            const int next=dev_ui::ribbon_next_block(tmin/16);
            if(next>=0){
                melonDS::Polygon& b=area_fill_poly[0];b=*last;
                int xmin=INT32_MAX;for(unsigned v=0;v<4;++v)xmin=std::min(xmin,last->Vertices[v]->FinalPosition[0]);
                for(unsigned v=0;v<4;++v){melonDS::Vertex& q=area_fill_vtx[v];q=*last->Vertices[v];b.Vertices[v]=&q;
                    const bool r=q.FinalPosition[0]!=xmin;
                    const int nx=r?std::min(width,right+104):right;
                    q.HiresPosition[0]+=(nx-q.FinalPosition[0])*16;q.FinalPosition[0]=nx;
                    q.TexCoords[0]=static_cast<int16_t>(umin+(r?(nx-right)*16:0));
                    q.TexCoords[1]=static_cast<int16_t>(q.TexCoords[1]-tmin+next*16);}
                b.XTop=b.Vertices[b.VTop]->FinalPosition[0];b.XBottom=b.Vertices[b.VBottom]->FinalPosition[0];
                area_fill_base=gpu.RenderNumPolygons;gpu.RenderPolygonRAM[area_fill_base]=&b;gpu.RenderNumPolygons+=1;area_fill_count=1;
            }
        }
    }
    // Taps on the moved map reach the game where it drew them (a scene group: taps pass through).
    if(ui_moved_count<ui_moved.size())ui_moved[ui_moved_count++]={-extra,0,255+extra,ow.ui_bottom-1,ow.shift+dev_ui::scene_group_tag};
    ++overworld_frames;
}
// ---- widescreen battle HUD shift (see dev_geometry.h) ----
static unsigned ui_shift;
static int ui_shift_left_only; // v0.4.3: > 0: only left-edge groups move, by this many px (dev_geometry_set_ui_shift_left_only)
constexpr int32_t ui_layer_depth=3000000; // HUD cards ~0.4M-0.6M, target cursor ~1.5K; world >= 13.7M
// v0.4.3: the cards the previous shifted frame moved (dev_ui::remember_moved); presentation only.
static std::array<dev_ui::Moved,dev_ui::max_moved> ui_prev_moved;static int ui_prev_moved_n;
static void shift_ui(){
    world_dial_state=0;
    ui_moved_count=0;
    if(poly_dump_now)std::fprintf(stderr,"DEV_UI_SHIFT active=%u width=%u\n",ui_shift,device().GetRenderWidth());
    if(!ui_shift){
        ui_prev_moved_n=0;
        // Classic view: tag the native dial without transforming any vertices.
        // This also handles entering or leaving the map while classic is open.
        auto& native=device();
        if(!menu_seen && native.GetRenderWidth()>256u){
            const int side=static_cast<int>(native.GetRenderWidth()-256u)/2;
            int left=0;melonDS::Polygon* fill=nullptr;dev_ui::WorldMapLayers layers;
            for(unsigned i=0;i<native.RenderNumPolygons;++i){
                if(overworld_map(native.RenderPolygonRAM[i],side,left,fill,layers) || fill || layers.paired()){
                    move_world_dial(side,false);break;
                }
            }
        }
        return;
    }
    auto& gpu=device();
    const int extra=static_cast<int>(ui_shift),mid=static_cast<int>(gpu.GetRenderWidth()-256u)/2;
    if(mid!=extra){ui_prev_moved_n=0;return;}
    if(menu_backdrop_count)save_page_text(extra); // v0.4.0: Save/Load page text at its DS spacing ("Loading", not "Loadng")
    // Grouping (bars stay; edge groups move): dev_ui_shift.hpp, unit-tested.
    static std::array<dev_ui::Card,dev_ui::max_cards> card;static std::array<unsigned,dev_ui::max_cards> index;
    static dev_ui::Result plan;
    int n=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons && n<dev_ui::max_cards;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        if(z>=ui_layer_depth)continue;
        if(std::find(menu_backdrop_polys.begin(),menu_backdrop_polys.begin()+menu_backdrop_count,p)!=menu_backdrop_polys.begin()+menu_backdrop_count)continue;
        dev_ui::Card c{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};
        for(unsigned v=0;v<p->NumVertices;++v){
            const int x=p->Vertices[v]->FinalPosition[0]-extra,y=p->Vertices[v]->FinalPosition[1];
            c.x0=std::min(c.x0,x);c.x1=std::max(c.x1,x-1);c.y0=std::min(c.y0,y);c.y1=std::max(c.y1,y-1);
        }
        // Battle tile pointer: one 12x23 card textured from a 16x32 image (dump 961-72, frames 10719/10767).
        c.pointer=c.x1-c.x0+1==12 && c.y1-c.y0+1==23 && ((p->TexParam>>20)&7u)==1u && ((p->TexParam>>23)&7u)==2u;
        // Bar identity (v0.4): the slices of one bar are cut from one atlas (different
        // texture addresses) but share palette, texture format and depth (law banner:
        // pal 0246, depth 65024, 966-79 dump 20440).
        c.tex=((p->TexParam>>26)&7u)?(static_cast<uint32_t>(p->TexPalette)&0x1fffu)|(((p->TexParam>>26)&7u)<<13)|((static_cast<uint32_t>(z)>>8)<<16)|1u:0u;
        index[static_cast<size_t>(n)]=i;card[static_cast<size_t>(n++)]=c;
    }
    uint32_t ftex=0,fpal=0;const bool frame_found=menu_frame(ftex,fpal); // before the frame moves (v0.4 restyle needs its texture)
    // v0.4 region overworld: its markers, cursor and labels move with the map (camera limit), not as edge cards.
    static OverworldScene ow;
    if(!frame_found)find_overworld(ow,extra);else ow=OverworldScene{};
    if(ow.shift){int m=0;
        for(int k=0;k<n;++k)if(!overworld_member(ow,gpu.RenderPolygonRAM[index[static_cast<size_t>(k)]])){
            card[static_cast<size_t>(m)]=card[static_cast<size_t>(k)];index[static_cast<size_t>(m)]=index[static_cast<size_t>(k)];++m;}
        n=m;}
    const bool framed=widen_menu_frame(extra); // area map: strips ending at an old edge meet the moved frame
    dev_ui::plan(card.data(),n,extra,plan,ui_prev_moved.data(),ui_prev_moved_n);
    if(ui_shift_left_only>0)dev_ui::keep_left_only(plan,n,ui_shift_left_only);
    dev_ui::ease_moves(card.data(),n,plan,ui_prev_moved.data(),ui_prev_moved_n);      // v0.4.3: sliding boxes and banners glide
    ui_prev_moved_n=dev_ui::remember_moved(card.data(),n,plan,ui_prev_moved.data());
    for(int k=0;k<n;++k){
        const size_t u=static_cast<size_t>(k);
        if(plan.bar[u] || !plan.dx[u] || plan.root[u]!=k)continue; // one record per moved group
        const dev_ui::Card g=dev_ui::group_box(card.data(),n,plan,k);
        if(ui_moved_count<ui_moved.size())ui_moved[ui_moved_count++]={g.x0,g.y0,g.x1,g.y1,plan.dx[u]};
    }
    // Bars whose ends ran past an old edge reach the widened edge (dev_ui::bar_end_right).
    for(int k=0;k<n;++k){
        const size_t u=static_cast<size_t>(k);const dev_ui::Card& c=card[u];
        if(!plan.bar[u] || !dev_ui::bar_core(c))continue;
        const int r=(plan.follow[u]&2)?extra:(framed && c.x1>=252 && c.x1<255+extra)?255+extra-c.x1:dev_ui::bar_end_right(c.x1,extra)-c.x1;
        const int l=(plan.follow[u]&1)?-extra:(framed && c.x0<=3 && c.x0>-extra)?-extra-c.x0:dev_ui::bar_end_left(c.x0,extra)-c.x0;
        if(!r && !l)continue;
        melonDS::Polygon* p=gpu.RenderPolygonRAM[index[u]];
        const int x0=c.x0+extra,x1=c.x1+1+extra; // vertex positions (exclusive right)
        for(unsigned v=0;v<p->NumVertices;++v){
            melonDS::Vertex* q=p->Vertices[v];
            const int d=q->FinalPosition[0]==x1?r:q->FinalPosition[0]==x0?l:0;
            q->FinalPosition[0]+=d;q->HiresPosition[0]+=d*16;
        }
        if(p->XTop==x1)p->XTop+=r;else if(p->XTop==x0)p->XTop+=l;
        if(p->XBottom==x1)p->XBottom+=r;else if(p->XBottom==x0)p->XBottom+=l;
    }
    if(poly_dump_now)for(int k=0;k<n;++k){const size_t u=static_cast<size_t>(k);
        std::fprintf(stderr,"DEV_UI_CARD %u box=%d,%d..%d,%d root=%d dx=%d bar=%d\n",index[u],card[u].x0,card[u].y0,card[u].x1,card[u].y1,plan.root[u],plan.dx[u],plan.bar[u]?1:0);}
    // v0.4.3: a wide slice kept as a sliding card reaches the widened edge like a bar's end
    // (dev_ui::card_end_right), so easing it into place never uncovers the scenery at the edge.
    for(int k=0;k<n;++k){
        const size_t u=static_cast<size_t>(k);const dev_ui::Card& c=card[u];
        if(plan.bar[u] || c.pointer || !dev_ui::bar_core(c))continue;
        const int r=dev_ui::card_end_right(c,plan.dx[u],extra),l=dev_ui::card_end_left(c,plan.dx[u],extra);
        if(!r && !l)continue;
        melonDS::Polygon* p=gpu.RenderPolygonRAM[index[u]];
        const int x0=c.x0+extra,x1=c.x1+1+extra;
        for(unsigned v=0;v<p->NumVertices;++v){
            melonDS::Vertex* q=p->Vertices[v];
            const int d=q->FinalPosition[0]==x1?r:q->FinalPosition[0]==x0?l:0;
            q->FinalPosition[0]+=d;q->HiresPosition[0]+=d*16;
        }
        if(p->XTop==x1)p->XTop+=r;else if(p->XTop==x0)p->XTop+=l;
        if(p->XBottom==x1)p->XBottom+=r;else if(p->XBottom==x0)p->XBottom+=l;
    }
    // Move each vertex once (strips share vertices).
    static std::array<melonDS::Vertex*,2048> moved;unsigned moved_n=0;
    for(int k=0;k<n;++k){
        const int d=plan.dx[static_cast<size_t>(k)];if(!d)continue;
        melonDS::Polygon* p=gpu.RenderPolygonRAM[index[static_cast<size_t>(k)]];
        for(unsigned v=0;v<p->NumVertices;++v){
            melonDS::Vertex* vertex=p->Vertices[v];
            if(std::find(moved.begin(),moved.begin()+moved_n,vertex)!=moved.begin()+moved_n)continue;
            if(moved_n<moved.size())moved[moved_n++]=vertex;
            vertex->FinalPosition[0]+=d;vertex->HiresPosition[0]+=d*16;
        }
        p->XTop+=d;p->XBottom+=d;
    }
    if(framed)restyle_area_map(extra,ftex,fpal); // v0.4: region badge with the corner; location panel re-laid
    if(framed)restyle_config(extra);               // v0.4.0: System menu > Config help box across the 16:9 frame
    if(menu_backdrop_count)restyle_save_header(extra); // v0.4.0: Save/Load header bar across the 16:9 width (owner choice A)
    if(ow.fill)widen_menu_fill(extra,ow.fill); // the frame is gone, but the backing can still stop short
    limit_overworld_camera(ow,extra);              // v0.4: the overworld's map fills the 16:9 view at its west end
    if(!frame_found && (ow.map || ow.fill || ow.layers.paired()))move_world_dial(extra);
}
extern "C" void dev_geometry_set_ui_shift(unsigned extra){ui_shift=extra;}
extern "C" void dev_geometry_set_ui_shift_left_only(int px){ui_shift_left_only=px>0?px:0;}
// v0.4.3 roster-only frames (dev_ui::hide_piece; off by default).
static std::array<dev_ui::HideRect,8> hidden_ui;static int hidden_ui_n;
extern "C" void dev_geometry_set_hidden_ui(const int* rects,int count){
    hidden_ui_n=0;
    for(int i=0;rects && i<count && hidden_ui_n<static_cast<int>(hidden_ui.size());++i)
        hidden_ui[static_cast<size_t>(hidden_ui_n++)]={rects[4*i],rects[4*i+1],rects[4*i+2],rects[4*i+3]};
}
// QA (IVALICE_DEV_HIDE_UI=from-to[,from-to], up to 4 ranges): every UI piece but portrait art on those frames.
static bool hide_ui_qa_now(){
    static std::array<std::pair<uint64_t,uint64_t>,4> ranges{};static int count=-1;
    if(count<0){count=0;const char* text=std::getenv("IVALICE_DEV_HIDE_UI");
        while(text && *text && count<4){
            char* end;const uint64_t a=std::strtoull(text,&end,10);if(end==text || *end!='-')break;
            text=end+1;const uint64_t b=std::strtoull(text,&end,10);if(end==text || b<a)break;
            ranges[static_cast<size_t>(count++)]={a,b};text=*end==','?end+1:end;
        }
        if(count)std::fprintf(stderr,"DEV_HIDE_UI qa ranges=%d\n",count);
    }
    const uint64_t frame=dev_video_frames();
    for(int i=0;i<count;++i)if(frame>=ranges[static_cast<size_t>(i)].first && frame<=ranges[static_cast<size_t>(i)].second)return true;
    return false;
}
// v0.4.3 (owner, Dec 12: "Yes, B + rework"): roster-only PRESENTATION while a Unit Info card replaces the game's own
// windows. The cards read those windows from the DS lower screen (the JOBS list, dialog text, descriptions), which is the
// middle of the same 3D render as the 16:9 picture, so the windows cannot simply be left out. Instead, right before the
// game's own render of a frame, the same polygon list is rendered once more with the replaced UI pieces left out; its rows
// are kept for the 16:9 picture of that frame (dev_geometry_wide_line), and the game's render (full) runs as before for
// the guest. Kept in the presentation: world geometry (units, plinths, floor), portrait art (256-colour tiles) and the
// game's HP card (DS bottom-left, dev_ui::presented_hud_keep). Cost: one extra 3D render per frame on those screens.
static int presented_ui_mode; // 0 off, 1 a Unit Info card is up, 2 the plain Unit Info roster (dev_geometry_set_presented_ui)
static std::vector<uint32_t> presented_rows;static bool presented_valid;static uint64_t presented_frames,presented_pieces;
// The presentation the current 16:9 rows were rendered for (0 the game's own). A request reaches the rows two pictures
// later, so the window compares this with what it wants to show (dev_unit_info_view.hpp).
static int presented_rows_mode;
extern "C" void dev_geometry_set_presented_ui(int mode){presented_ui_mode=mode==1 || mode==2?mode:0;}
extern "C" int dev_geometry_presented_mode(void){return presented_rows_mode;}
static void render_presentation(melonDS::GPU3D& gpu){
    presented_valid=false;presented_rows_mode=0;
    if(!presented_ui_mode || device().GetRenderWidth()<=256u || gpu.AbortFrame)return;
    presented_rows_mode=presented_ui_mode; // from here on the rows are this presentation's (the game's render when nothing changes)
    const int mid=static_cast<int>(device().GetRenderWidth()-256u)/2;
    static std::vector<melonDS::Polygon*> left_out,hud;left_out.clear();hud.clear();
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        if(z>=ui_layer_depth)continue; // world geometry: units, plinths, floor
        dev_ui::Card c{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};
        for(unsigned v=0;v<p->NumVertices;++v){
            const int x=p->Vertices[v]->FinalPosition[0]-mid,y=p->Vertices[v]->FinalPosition[1];
            c.x0=std::min(c.x0,x);c.x1=std::max(c.x1,x-1);c.y0=std::min(c.y0,y);c.y1=std::max(c.y1,y-1);
        }
        // v0.4.3 (owner, Dec 12: frame at the canvas's left edge): the game's portrait and HP card move to the 16:9 left
        // edge in the presented picture only (the guest's render, which the cards read, keeps them at their DS places).
        if(dev_ui::presented_hud(c,p->TexParam)){hud.push_back(p);continue;}
        if(presented_ui_mode==1 && dev_ui::presented_leave_out(c,p->TexParam)){p->Degenerate=true;left_out.push_back(p);}
    }
    if(left_out.empty() && hud.empty())return; // nothing to change: the game's render is the picture
    if(!hud.empty())move_poly_list(hud.data(),static_cast<unsigned>(hud.size()),-mid,0);
    gpu.RenderFrameIdentical=false;   // never reuse a buffer: the next render must be the full one
    render_3d_frame(gpu);gpu.VCount144(machine->GPU);
    const unsigned w=device().GetRenderWidth();
    presented_rows.resize(static_cast<size_t>(w)*192u);
    for(int y=0;y<192;++y)std::copy_n(device().GetLine(y),w,presented_rows.data()+static_cast<size_t>(y)*w);
    for(melonDS::Polygon* p:left_out)p->Degenerate=false;
    if(!hud.empty())move_poly_list(hud.data(),static_cast<unsigned>(hud.size()),mid,0);
    gpu.RenderFrameIdentical=false;
    presented_valid=true;++presented_frames;presented_pieces+=left_out.size();
}
static void presented_report(){if(presented_frames)std::fprintf(stderr,"DEV_PRESENTED_UI frames=%llu pieces=%llu\n",static_cast<unsigned long long>(presented_frames),static_cast<unsigned long long>(presented_pieces));}
static uint64_t hidden_ui_pieces;
static bool hide_portrait_qa(){static int on=-1;if(on<0){const char* v=std::getenv("IVALICE_DEV_HIDE_UI_PORTRAIT");on=v && v[0]=='1' && !v[1];}return on==1;}
static void hide_ui(){
    const bool qa=hide_ui_qa_now();
    if(!qa && !hidden_ui_n)return;
    const dev_ui::HideRect* rects=qa?&dev_ui::every_ui_piece:hidden_ui.data();const int n=qa?1:hidden_ui_n;
    auto& gpu=device();
    const int mid=static_cast<int>(gpu.GetRenderWidth()-256u)/2;
    unsigned hidden=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        if(z>=ui_layer_depth)continue; // world geometry: units, plinths, floor
        dev_ui::Card c{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};
        for(unsigned v=0;v<p->NumVertices;++v){
            const int x=p->Vertices[v]->FinalPosition[0]-mid,y=p->Vertices[v]->FinalPosition[1];
            c.x0=std::min(c.x0,x);c.x1=std::max(c.x1,x-1);c.y0=std::min(c.y0,y);c.y1=std::max(c.y1,y-1);
        }
        // QA only (IVALICE_DEV_HIDE_UI_PORTRAIT=1 with IVALICE_DEV_HIDE_UI): the portrait too, to count units and plinths alone.
        const uint32_t tex=qa && hide_portrait_qa()?0u:p->TexParam;
        if(dev_ui::hide_piece(c,tex,rects,n)){p->Degenerate=true;++hidden_ui_pieces;++hidden;}
    }
    if(qa)std::fprintf(stderr,"DEV_HIDE_UI frame=%llu hidden=%u total=%llu\n",static_cast<unsigned long long>(dev_video_frames()),hidden,
                       static_cast<unsigned long long>(hidden_ui_pieces));
}
extern "C" unsigned dev_geometry_ui_groups(const DevUiGroup** groups){if(groups)*groups=ui_moved.data();return ui_moved_count;}
// 966 + widescreen: the 966 3D timing switches (late wait, early start) around ws6's
// presentation-only polygon edits, which run right after the VBlank swap and before the
// next frame's render starts (at 192 with IVALICE_DEV_3D_START=192, else at 215).
extern "C" void dev_geometry_raster(unsigned y){
    auto& gpu = device();
    if(y == 144){
        if(!late_3d_wait())gpu.VCount144(machine->GPU);
    } else if(y == 192){
        if(late_3d_wait())gpu.VCount144(machine->GPU);
        rows_check();
        if(spell_wings.enabled())spell_wings.restore(gpu);
        if(area_fill_count){gpu.RenderNumPolygons=area_fill_base;area_fill_count=0;} // v0.4 panel copies are one frame's
        gpu.VBlank();
        poly_dump();
        widen_backdrop();
        menu_seen=false;menu_backdrop_count=0;
        // The menu backdrop is stretched every frame (like the battle backdrop) so the
        // width gate sees covered strips; the menu frame only moves with the 16:9 view.
        if(backdrop_on() && device().GetRenderWidth()>256u){
            const int extra=static_cast<int>(device().GetRenderWidth()-256u)/2;
            widen_menu_backdrop(extra);
            uint32_t tex=0,pal=0;
            if(menu_frame(tex,pal)){menu_seen=true;widen_menu_fill(extra);}
        }
        hide_ui(); // v0.4.3: before the shift, so the rectangles are the DS screen's own (hidden pieces never move)
        shift_ui();
        if(spell_wings.enabled())spell_wings.install(gpu, dev_video_wide_effect_visible() != 0);
        if(early_3d_start()){render_presentation(gpu);render_3d_frame(gpu);early_started=true;++early_frames;}
        else{presented_valid=false;presented_rows_mode=0;}
    } else if(y == 215){
        if(early_started){early_started=false;
            const uint64_t now=nds_vram_texture_generation();
            bool keep=machine->GPU.FrozenTextureViews || (now==texture_generation && now==palette_generation);
            if(!keep && snapshot_bytes_unchanged()){texture_generation=palette_generation=now;keep=true;++early_same;}
            if(keep){++early_kept;if(early_3d_start()==2)early_check(gpu);return;}
            gpu.VCount144(machine->GPU); // let the early frame finish; its result is replaced
            ++early_rerendered;
        }
        render_presentation(gpu);
        render_3d_frame(gpu);
    }
}
// Developer snapshots (dev_snapshot.h). The 3D worker is first allowed to finish the frame it
// may be drawing; whether VCount144 still has a finished frame to collect (the RenderDone
// token) is part of the state. melonDS's own serializer stores the geometry engine (it turns
// the polygon/vertex pointers into indexes); the members it leaves out (pipeline timing,
// clip matrix cache, RenderFrameIdentical) are stored beside it, with the finished frame's
// colour/depth/attribute buffers (an identical next frame is not redrawn), the texture views
// the frame was drawn from and this adapter's own fields. Widescreen presentation helpers
// (spell wings, backdrop/menu stretching, UI shift) are rebuilt from the next frame.
namespace {
constexpr int DevSnapSoftBuffer=(448+2)*194*2; // SoftRenderer BufferSize*2 (checked by the instantiation below)
struct DevSnapColor {using type=melonDS::u32 (melonDS::SoftRenderer::*)[DevSnapSoftBuffer];friend type dev_rows_member(DevSnapColor);};
struct DevSnapDepth {using type=melonDS::u32 (melonDS::SoftRenderer::*)[DevSnapSoftBuffer];friend type dev_rows_member(DevSnapDepth);};
struct DevSnapAttr {using type=melonDS::u32 (melonDS::SoftRenderer::*)[DevSnapSoftBuffer];friend type dev_rows_member(DevSnapAttr);};
struct DevSnapShadow {using type=bool melonDS::SoftRenderer::*;friend type dev_rows_member(DevSnapShadow);};
struct DevSnapIdentical {using type=bool melonDS::SoftRenderer::*;friend type dev_rows_member(DevSnapIdentical);};
struct DevSnapRendering {using type=std::atomic_bool melonDS::SoftRenderer::*;friend type dev_rows_member(DevSnapRendering);};
template struct DevRowsAccess<DevSnapColor,&melonDS::SoftRenderer::ColorBuffer>;
template struct DevRowsAccess<DevSnapDepth,&melonDS::SoftRenderer::DepthBuffer>;
template struct DevRowsAccess<DevSnapAttr,&melonDS::SoftRenderer::AttrBuffer>;
template struct DevRowsAccess<DevSnapShadow,&melonDS::SoftRenderer::PrevIsShadowMask>;
template struct DevRowsAccess<DevSnapIdentical,&melonDS::SoftRenderer::FrameIdentical>;
template struct DevRowsAccess<DevSnapRendering,&melonDS::SoftRenderer::RenderThreadRendering>;
}
// Waits until no 3D frame is being drawn; returns the RenderDone tokens left for VCount144.
static unsigned snapshot_quiesce(melonDS::SoftRenderer& soft){
    (void)finished_row(soft,191); // every row of the current frame is finished
    const std::atomic_bool& rendering=soft.*dev_rows_member(DevSnapRendering{});
    while(rendering.load(std::memory_order_acquire))std::this_thread::yield(); // RenderDone is posted before this clears
    melonDS::Platform::Semaphore* const done=soft.*dev_rows_member(DevRowsRenderDone{});
    std::lock_guard lock(done->mutex);return done->count;
}
extern "C" void dev_geometry_snapshot(DevSnap* snap){
    auto& gpu=device();auto& soft=soft_renderer();
    unsigned done_tokens=snapshot_quiesce(soft);
    DEV_SNAP(snap,done_tokens);
    DEV_SNAP(snap,irq_level);DEV_SNAP(snap,fifo_stalled);DEV_SNAP(snap,power);
    DEV_SNAP(snap,texture_generation);DEV_SNAP(snap,palette_generation);DEV_SNAP(snap,early_started);
    DEV_SNAP(snap,early_frames);DEV_SNAP(snap,early_kept);DEV_SNAP(snap,early_same);DEV_SNAP(snap,early_rerendered);
    DEV_SNAP(snap,machine->ARM9Timestamp);
    unsigned width=gpu.GetRenderWidth();DEV_SNAP(snap,width);
    if(width!=gpu.GetRenderWidth())dev_snap_fail(snap,"snapshot: 3D render width differs (use the same IVALICE_DEV_WIDE setting)");
    // DoSavestate wakes the renderer even on a write. The snapshot already
    // includes the finished rows. Let the worker acknowledge without redrawing
    // them, and fence it before touching the live list or the saved buffers.
    bool& identical=soft.*dev_rows_member(DevSnapIdentical{});
    const bool was_identical=identical;
    identical=true;
    const void* loaded=nullptr;
    if(dev_snap_saving(snap)){
        melonDS::Savestate state;if(state.Error)dev_snap_fail(snap,"snapshot: 3D state buffer");
        // The serializer indexes every slot relative to PolygonRAM. Temporary
        // menu/area copies and spell strips live outside it, even in stale slots.
        const auto live_list=gpu.RenderPolygonRAM;
        const auto live_count=gpu.RenderNumPolygons;
        const auto live_identical=gpu.RenderFrameIdentical;
        spell_wings.snapshot_originals(gpu);
        if(area_fill_count)gpu.RenderNumPolygons=area_fill_base;
        if(gpu.RenderNumPolygons>gpu.RenderPolygonRAM.size())dev_snap_fail(snap,"snapshot: invalid polygon count");
        std::fill(gpu.RenderPolygonRAM.begin()+gpu.RenderNumPolygons,gpu.RenderPolygonRAM.end(),nullptr);
        gpu.DoSavestate(&state);
        if(!state.Error)(void)snapshot_quiesce(soft);
        gpu.RenderPolygonRAM=live_list;
        gpu.RenderNumPolygons=live_count;
        gpu.RenderFrameIdentical=live_identical;
        identical=was_identical;
        state.Finish();if(state.Error || !state.Length())dev_snap_fail(snap,"snapshot: 3D serialize failed");
        dev_snap_vblob(snap,"gpu3d.melonds",state.Buffer(),state.Length(),&loaded);
    }else{
        const size_t size=dev_snap_vblob(snap,"gpu3d.melonds",nullptr,0,&loaded);
        std::vector<uint8_t> bytes(static_cast<const uint8_t*>(loaded),static_cast<const uint8_t*>(loaded)+size);
        melonDS::Savestate state(bytes.data(),static_cast<melonDS::u32>(bytes.size()),false);
        if(state.Error)dev_snap_fail(snap,"snapshot: 3D stream invalid");
        gpu.DoSavestate(&state);if(state.Error)dev_snap_fail(snap,"snapshot: 3D section corrupt");
        (void)snapshot_quiesce(soft);
        // The previous scene must not put its temporary list back at VBlank.
        spell_wings.reset();
        area_fill_count=area_fill_base=0;
    }
    DEV_SNAP(snap,gpu.CycleCount);DEV_SNAP(snap,gpu.VertexPipeline);DEV_SNAP(snap,gpu.NormalPipeline);
    DEV_SNAP(snap,gpu.PolygonPipeline);DEV_SNAP(snap,gpu.VertexSlotCounter);DEV_SNAP(snap,gpu.VertexSlotsFree);
    DEV_SNAP(snap,gpu.ClipMatrix);DEV_SNAP(snap,gpu.ClipMatrixDirty);DEV_SNAP(snap,gpu.SpecRecip);
    DEV_SNAP(snap,gpu.ProjMatrixStackPointer);DEV_SNAP(snap,gpu.PosMatrixStackPointer);DEV_SNAP(snap,gpu.TexMatrixStackPointer);
    DEV_SNAP(snap,gpu.RenderFrameIdentical);DEV_SNAP(snap,gpu.AbortFrame);DEV_SNAP(snap,gpu.Timestamp);
    auto& flat=machine->GPU;
    DEV_SNAP(snap,flat.VRAMFlat_Texture);DEV_SNAP(snap,flat.VRAMFlat_TexPal);
    DEV_SNAP(snap,flat.TextureViewVersion);DEV_SNAP(snap,flat.TexPalViewVersion);DEV_SNAP(snap,flat.FrozenTextureViews);
    dev_snap_blob(snap,"soft.color",soft.*dev_rows_member(DevSnapColor{}),sizeof(melonDS::u32)*DevSnapSoftBuffer);
    dev_snap_blob(snap,"soft.depth",soft.*dev_rows_member(DevSnapDepth{}),sizeof(melonDS::u32)*DevSnapSoftBuffer);
    dev_snap_blob(snap,"soft.attr",soft.*dev_rows_member(DevSnapAttr{}),sizeof(melonDS::u32)*DevSnapSoftBuffer);
    dev_snap_blob(snap,"soft.prev_shadow",&(soft.*dev_rows_member(DevSnapShadow{})),sizeof(bool));
    dev_snap_blob(snap,"soft.frame_identical",&(soft.*dev_rows_member(DevSnapIdentical{})),sizeof(bool));
    // DoSavestate reset the worker's semaphores: give back the finished frame VCount144 collects.
    std::atomic_int& rows=soft.*dev_rows_member(DevRowsProgress{});rows.store(192,std::memory_order_release);
    melonDS::Platform::Semaphore* const done=soft.*dev_rows_member(DevRowsRenderDone{});
    melonDS::Platform::Semaphore_Reset(done);if(done_tokens)melonDS::Platform::Semaphore_Post(done,static_cast<int>(done_tokens));
}
extern "C" void dev_geometry_frame(){auto& gpu=device();if(gpu.AbortFrame){gpu.RestartFrame(machine->GPU);gpu.AbortFrame=false;}}
// Widescreen: the vendored renderer renders RenderWidth pixels (its own
// presentation-side "enhanced full viewport" path); the guest keeps the middle 256.
static unsigned centre_offset(){return (device().GetRenderWidth()-256u)/2u;}
extern "C" const uint32_t* dev_geometry_line(int y){if(y<0 || y>=192)dev_fail("invalid geometry scanline");return device().GetLine(y)+centre_offset();}
extern "C" const uint32_t* dev_geometry_attributes(int y){const uint32_t* a=device().GetAttrLine(y);return a?a+centre_offset():nullptr;}
extern "C" void dev_geometry_set_width(unsigned width){device().SetRenderWidth(width);}
extern "C" unsigned dev_geometry_width(){return machine?device().GetRenderWidth():256u;}
extern "C" const uint32_t* dev_geometry_wide_line(int y){
    if(y<0 || y>=192)dev_fail("invalid geometry scanline");
    if(presented_valid && presented_rows.size()==static_cast<size_t>(device().GetRenderWidth())*192u) // roster-only presentation
        return presented_rows.data()+static_cast<size_t>(y)*device().GetRenderWidth();
    return device().GetLine(y);
}
extern "C" void dev_geometry_xpos(uint16_t value){device().SetRenderXPos(value);}
extern "C" uint16_t dev_geometry_get_xpos(){return device().GetRenderXPos();}
extern "C" unsigned dev_geometry_polygons(){return spell_wings.guest_count(device().RenderNumPolygons);}
extern "C" int dev_geometry_perspective(){return device().RenderFrameHasPerspectiveProjection();}
extern "C" uint32_t dev_geometry_irq(){device().CheckFIFOIRQ();return irq_level;}
extern "C" int dev_geometry_dma_ready(){return machine && (power&8) && device().CmdFIFO.Level()<128;}
extern "C" int dev_geometry_stalled(){return fifo_stalled;}
extern "C" int dev_geometry_idle(){
    if(!machine)return 1;
    auto& gpu=device();
    return !fifo_stalled && gpu.CmdFIFO.IsEmpty() && gpu.CmdPIPE.IsEmpty() && !(gpu.GXStat&(1u<<27));
}
extern "C" unsigned dev_geometry_stall_ticks(){return static_cast<unsigned>(std::max(1,device().CyclesToRunFor()));}
// Side-effect-free byte read of the write-only toon table (0x04000380-0x040003BF),
// used only by native-mode shadow checks to compare what guest stores left there.
extern "C" int dev_geometry_peek_toon(uint32_t a,uint8_t* value){
    if(!machine || a<0x04000380u || a>=0x040003c0u)return 0;
    *value=reinterpret_cast<const uint8_t*>(device().ToonTable)[a-0x04000380u];return 1;
}
// Presentation-only internal render scale (dev_render_scale.hpp). Called after the last scanline
// of the picture was composed and before the VBlank swap: the polygon list and the texture
// snapshot are still the ones that picture was drawn from, and every row is finished.
static dev_render_scale::Renderer scaled_3d;
static unsigned long long scaled_refused[dev_render_scale::REFUSE_COUNT],scaled_checked,scaled_check_diffs;
static void scaled_tile_setting(){
    static bool done=false;if(done)return;done=true;
    // IVALICE_DEV_RENDER_SCALE_TILE=WxH (diagnostic): smaller tiles, to test the seams.
    if(const char* v=std::getenv("IVALICE_DEV_RENDER_SCALE_TILE");v && *v){
        int w=0,h=0;if(std::sscanf(v,"%dx%d",&w,&h)!=2 || w<8 || h<8)dev_fail("IVALICE_DEV_RENDER_SCALE_TILE must be WxH");
        scaled_3d.set_tile(w,h);
    }
    // IVALICE_DEV_SPRITE_PACK=<file>.ivsp: hand-made high-resolution unit art, drawn only in the scaled picture.
    if(const char* v=std::getenv("IVALICE_DEV_SPRITE_PACK");v && *v){
        if(!scaled_3d.load_pack(v)){std::fprintf(stderr,"DEV_SPRITE_PACK error=%s\n",scaled_3d.pack_error().c_str());dev_fail("IVALICE_DEV_SPRITE_PACK could not be loaded");}
        std::fprintf(stderr,"DEV_SPRITE_PACK entries=%zu\n",scaled_3d.pack_entries());
    }
}
extern "C" const uint32_t* dev_geometry_scaled_frame(unsigned scale,unsigned* width,unsigned* height,unsigned* refused){
    if(!machine || scale<1 || scale>4)return nullptr;
    scaled_tile_setting();
    unsigned why=0;const uint32_t* frame=scaled_3d.render(machine->GPU,device().GetRenderWidth(),scale,&why);
    if(refused)*refused=why;
    if(!frame){++scaled_refused[why];return nullptr;}
    if(width)*width=scaled_3d.width();
    if(height)*height=scaled_3d.height();
    return frame;
}
extern "C" unsigned long long dev_geometry_scaled_check(){
    if(!machine || device().AbortFrame)return 0;
    unsigned w=0,h=0,why=0;const uint32_t* frame=dev_geometry_scaled_frame(1u,&w,&h,&why);
    if(!frame)return 0;
    unsigned long long diffs=0;int first_x=-1,first_y=-1;
    for(int y=0;y<192;++y){const uint32_t* row=device().GetLine(y);
        for(unsigned x=0;x<w;++x)if(row[x]!=frame[static_cast<size_t>(y)*w+x]){if(!diffs){first_x=static_cast<int>(x);first_y=y;}++diffs;}}
    ++scaled_checked;scaled_check_diffs+=diffs;
    if(diffs)std::fprintf(stderr,"DEV_RENDER_SCALE_CHECK frame_diffs=%llu first=%d,%d\n",diffs,first_x,first_y);
    return diffs;
}
extern "C" void dev_geometry_scaled_report(){
    std::fprintf(stderr,"DEV_RENDER_SCALE frames=%llu tiles=%llu checked=%llu check_diffs=%llu pack_replaced=%llu pack_no_room=%llu",
        scaled_3d.frames_drawn(),scaled_3d.tiles_drawn(),scaled_checked,scaled_check_diffs,scaled_3d.pack_replaced(),scaled_3d.pack_no_room());
    for(unsigned i=1;i<dev_render_scale::REFUSE_COUNT;++i)if(scaled_refused[i])
        std::fprintf(stderr," refused_%s=%llu",dev_render_scale::refusal_name(i),scaled_refused[i]);
    std::fprintf(stderr,"\n");
}
extern "C" void dev_geometry_sprite_dump(const char* path){
    if(!machine)return;
    std::FILE* out=std::fopen(path,"w");if(!out)dev_fail("sprite dump open");
    dev_render_scale::Renderer::dump_sprites(machine->GPU,out);
    std::fclose(out);
}
