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
#include "vram.h"
#include "dev_ui_shift.hpp"
#include "dev_wide_effect.hpp"
#include <memory>
#include <array>
#include <algorithm>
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
static void rows_report();static void early_report();
extern "C" void dev_geometry_shutdown(){if(machine){rows_report();early_report();}machine.reset();irq_level=0;fifo_stalled=false;}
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
constexpr int32_t backdrop_depth=16760000; // far-plane backdrop pieces ~16.77M; drifting clouds ~16.6M and distant terrain tiles ~16.1-16.35M stay as drawn
static int backdrop_mode=-1;
static uint64_t backdrop_ids[2];static uint32_t backdrop_clear_id;
static int backdrop_on(){
    if(backdrop_mode<0){const char* t=std::getenv("IVALICE_DEV_WIDE_BACKDROP");backdrop_mode=t && t[0]=='1' && !t[1];
        if(backdrop_mode)std::fprintf(stderr,"DEV_WIDE_BACKDROP on\n");}
    return backdrop_mode;
}
static unsigned long long backdrop_widened,backdrop_refused;
static void widen_backdrop(){
    backdrop_ids[0]=backdrop_ids[1]=0;
    if(!backdrop_on() && !spell_wings.enabled())return;
    auto& gpu=device();
    const int width=static_cast<int>(gpu.GetRenderWidth()),extra=(width-256)/2;
    if(extra<=0)return;
    backdrop_clear_id=(gpu.RenderClearAttr1>>24)&63u;
    if(!backdrop_on())return;
    static std::array<melonDS::Vertex*,512> moved;unsigned moved_n=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || p->NumVertices!=4 || p->PerspectiveProjection || p->Type)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<4;++v)z=std::min(z,p->FinalZ[v]);
        if(z<backdrop_depth)continue;
        int x0=INT32_MAX,x1=INT32_MIN,y0=INT32_MAX,y1=INT32_MIN;
        for(unsigned v=0;v<4;++v){const melonDS::Vertex* q=p->Vertices[v];
            x0=std::min(x0,q->FinalPosition[0]);x1=std::max(x1,q->FinalPosition[0]);y0=std::min(y0,q->FinalPosition[1]);y1=std::max(y1,q->FinalPosition[1]);}
        // The game's quads run from DS x 0 to 255 (the last column stays uncovered on the DS) or 256.
        const bool left=x0==extra,right=x1==extra+255 || x1==extra+256;
        if(!left && !right)continue;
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
            if(ok && left && right){
                ok=(a1-a0)%n==0;const int ds=ok?(a1-a0)/n:0;s0=a0-ds*(x0-nx0);s1=a1+ds*(nx1-x1);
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
static void widen_menu_fill(int extra){
    auto& gpu=device();const int width=static_cast<int>(gpu.GetRenderWidth());bool any=false;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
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
extern "C" unsigned dev_geometry_wide_scene(){
    constexpr int32_t world_depth=13700000; // battle terrain >= ~13.7M; screen cards and the area map are nearer
    auto& gpu=device();unsigned n=0;
    for(unsigned i=0;i<gpu.RenderNumPolygons;++i){
        const melonDS::Polygon* p=gpu.RenderPolygonRAM[i];
        if(p->Degenerate || !p->NumVertices)continue;
        int32_t z=INT32_MAX;for(unsigned v=0;v<p->NumVertices;++v)z=std::min(z,p->FinalZ[v]);
        n+=z>=world_depth && z<backdrop_depth;
    }
    uint32_t tex=0,pal=0;
    const int extra=static_cast<int>(gpu.GetRenderWidth()-256u)/2;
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
extern "C" void dev_geometry_backdrop_ids(uint64_t* opaque,uint64_t* translucent,uint32_t* clear_id){
    *opaque=backdrop_ids[0];*translucent=backdrop_ids[1];*clear_id=backdrop_clear_id;
    spell_wings.coverage_ids(*opaque, *translucent);
}
extern "C" void dev_geometry_backdrop_report(){
    if(spell_wings.enabled())std::fprintf(stderr,"DEV_WIDE_EFFECTS paired_frames=%llu\n",spell_wings.widened_frames());
    if(backdrop_mode>0)std::fprintf(stderr,"DEV_WIDE_BACKDROP widened=%llu refused=%llu\n",backdrop_widened,backdrop_refused);
    if(menu_fill_frames)std::fprintf(stderr,"DEV_WIDE_MENU_FILL frames=%u\n",menu_fill_frames);
}
extern "C" const uint32_t* dev_geometry_wide_attributes(int y){return device().GetAttrLine(y);}
// ---- widescreen battle HUD shift (see dev_geometry.h) ----
static unsigned ui_shift;
static std::array<DevUiGroup,32> ui_moved{};static unsigned ui_moved_count;
constexpr int32_t ui_layer_depth=3000000; // HUD cards ~0.4M-0.6M, target cursor ~1.5K; world >= 13.7M
static void shift_ui(){
    ui_moved_count=0;
    if(poly_dump_now)std::fprintf(stderr,"DEV_UI_SHIFT active=%u width=%u\n",ui_shift,device().GetRenderWidth());
    if(!ui_shift)return;
    auto& gpu=device();
    const int extra=static_cast<int>(ui_shift),mid=static_cast<int>(gpu.GetRenderWidth()-256u)/2;
    if(mid!=extra)return;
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
        index[static_cast<size_t>(n)]=i;card[static_cast<size_t>(n++)]=c;
    }
    const bool framed=widen_menu_frame(extra); // area map: strips ending at an old edge meet the moved frame
    dev_ui::plan(card.data(),n,extra,plan);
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
}
extern "C" void dev_geometry_set_ui_shift(unsigned extra){ui_shift=extra;}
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
        shift_ui();
        if(spell_wings.enabled())spell_wings.install(gpu, dev_video_wide_effect_visible() != 0);
        if(early_3d_start()){render_3d_frame(gpu);early_started=true;++early_frames;}
    } else if(y == 215){
        if(early_started){early_started=false;
            const uint64_t now=nds_vram_texture_generation();
            bool keep=machine->GPU.FrozenTextureViews || (now==texture_generation && now==palette_generation);
            if(!keep && snapshot_bytes_unchanged()){texture_generation=palette_generation=now;keep=true;++early_same;}
            if(keep){++early_kept;if(early_3d_start()==2)early_check(gpu);return;}
            gpu.VCount144(machine->GPU); // let the early frame finish; its result is replaced
            ++early_rerendered;
        }
        render_3d_frame(gpu);
    }
}
extern "C" void dev_geometry_frame(){auto& gpu=device();if(gpu.AbortFrame){gpu.RestartFrame(machine->GPU);gpu.AbortFrame=false;}}
// Widescreen: the vendored renderer renders RenderWidth pixels (its own
// presentation-side "enhanced full viewport" path); the guest keeps the middle 256.
static unsigned centre_offset(){return (device().GetRenderWidth()-256u)/2u;}
extern "C" const uint32_t* dev_geometry_line(int y){if(y<0 || y>=192)dev_fail("invalid geometry scanline");return device().GetLine(y)+centre_offset();}
extern "C" const uint32_t* dev_geometry_attributes(int y){const uint32_t* a=device().GetAttrLine(y);return a?a+centre_offset():nullptr;}
extern "C" void dev_geometry_set_width(unsigned width){device().SetRenderWidth(width);}
extern "C" unsigned dev_geometry_width(){return machine?device().GetRenderWidth():256u;}
extern "C" const uint32_t* dev_geometry_wide_line(int y){if(y<0 || y>=192)dev_fail("invalid geometry scanline");return device().GetLine(y);}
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
