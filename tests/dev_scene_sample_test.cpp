/* Authored frame producer around the real development clock/capture code.
 * No game, guest CPU execution, or upstream renderer implementation. */
#include "dev_video.h"
extern "C" {
#include "dev_dma.h"
}
#include "gpu2d.h"
#include "vram.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <thread>
#include <cstring>
static unsigned produced,scanlines;
static std::array<uint32_t,256*192> screens[2];
extern "C" void dev_fail(const char* reason){std::fprintf(stderr,"AUTHORED_STOP %s\n",reason);std::exit(86);}
void nds_gpu2d_set_threaded(bool,unsigned){}
void nds_gpu2d_set_adaptive_workers(unsigned){}
void nds_gpu2d_set_direct_present(bool){}
void nds_gpu2d_shutdown_workers(){}
void nds_gpu2d_reset(){produced=scanlines=0;}
void nds_gpu2d_start_frame(){}
void nds_gpu2d_vblank(){}
void nds_gpu2d_render_scanline(int){++scanlines;}
void nds_gpu2d_render_frame(){dev_fail("unexpected extra render");}
void nds_gpu2d_finish_frame(){
    ++produced;
    std::fill(screens[0].begin(),screens[0].end(),(produced<<16)|0x0203u);
    std::fill(screens[1].begin(),screens[1].end(),0x070009u|(produced<<8));
}
const uint32_t* nds_gpu2d_framebuffer(int screen){return screens[screen].data();}
uint32_t nds_gpu2d_read(uint32_t,uint32_t){return 0;}
void nds_gpu2d_write(uint32_t,uint32_t,uint32_t){}
void nds_vram_reset(){}
void nds_vram_map(unsigned,uint8_t){}
uint8_t nds_vramcnt(unsigned){return 0;}
uint8_t nds_vramstat(){return 0;}
uint32_t nds_video_read(int,uint32_t,uint32_t){return 0;}
void nds_video_write(int,uint32_t,uint32_t,uint32_t){}
// For the wide pictures and the speed report, which this test never asks for.
static const uint8_t empty_memory[0x400]{};
void nds_gpu2d_drain(uint32_t){}
uint32_t nds_vram_read_bg(int,uint32_t,uint32_t){return 0;}
uint32_t nds_vram_read_obj(int,uint32_t,uint32_t){return 0;}
const uint8_t* nds_vram_renderer_palette(int){return empty_memory;}
const uint8_t* nds_vram_renderer_oam(int){return empty_memory;}
const uint32_t* nds_gpu2d_adaptive_framebuffer(int screen,uint16_t* width){*width=256;return screens[screen].data();}
void nds_gpu2d_profile(NdsGpu2dProfile* out){*out={};}
void nds_gpu2d_dev_late_stats(uint64_t* frames,uint64_t* fallbacks,uint64_t* rows){*frames=*fallbacks=*rows=0;}
const char* nds_gpu2d_fence_cause_name(uint32_t){return "";}
const char* nds_gpu2d_adaptive_fallback_name(uint32_t){return "";}
static DevDma dma;
static unsigned vblank_edges;
static void request_vblank_dma(){++vblank_edges;dev_dma_vblank(&dma);}
static unsigned hblank_edges;
static void request_hblank_dma(){++hblank_edges;dev_dma_hblank(&dma);}
static int hblank_dma_clock_test(){
    constexpr uint64_t line=2130, period=263*line;
    DevDmaUnit unit{};
    dev_dma_reset(&dma);dev_video_reset();
    dev_video_set_hblank_callback(request_hblank_dma);
    // ARM9 repeats a halfword and increments its source at each visible HBlank.
    // ARM7 timing 2 still means cartridge, even with no card request pending.
    if(dev_dma_write(&dma,0,0x040000b8,4,0xd2000001)!=DEV_DMA_OK ||
       dev_dma_write(&dma,1,0x040000b8,4,0xa0000001)!=DEV_DMA_OK)return 5;
    dev_dma_vblank(&dma);
    for(unsigned y=0;y<192;++y){
        auto edge=y*line+1606;
        dev_video_time(edge-1);
        if(hblank_edges!=y || dev_dma_next(&dma,0,&unit))return 5;
        dev_video_time(edge);dev_video_time(edge);
        if(hblank_edges!=y+1 || !dev_dma_next(&dma,0,&unit) ||
           unit.source!=2*y || unit.width!=2 || dev_dma_complete(&dma,0,0)!=0x100 ||
           dev_dma_next(&dma,1,&unit))return 5;
    }
    dev_video_time(period+1605);
    if(hblank_edges!=192 || dev_dma_next(&dma,0,&unit))return 5;
    dev_video_time(period+1606);
    if(hblank_edges!=193 || !dev_dma_next(&dma,0,&unit) || unit.source!=384)return 5;
    // Arm a one-shot channel just after an edge. The HBlank level is still
    // high, but the transfer may only start on the following scanline.
    dev_dma_write(&dma,0,0x040000b8,4,0);
    dev_video_time(period+1607);
    if(dev_dma_write(&dma,0,0x040000b8,4,0xd0000001)!=DEV_DMA_OK)return 5;
    dev_video_time(period+line+1605);
    if(dev_dma_next(&dma,0,&unit))return 5;
    dev_video_time(period+line+1606);
    if(!dev_dma_next(&dma,0,&unit) || dev_dma_complete(&dma,0,0)!=0x100 ||
       dev_dma_next(&dma,0,&unit))return 5;
    dev_video_reset();dev_video_time(period);
    if(hblank_edges!=194)return 5;
    dev_video_shutdown();return 0;
}
static int vblank_dma_clock_test(){
    const uint64_t edge=192u*2130u,period=263u*2130u;
    DevDmaUnit unit{};
    dev_dma_reset(&dma);dev_video_reset();dev_video_set_vblank_callback(request_vblank_dma);
    if(dev_dma_write(&dma,0,0x040000b8,4,0x88000001)!=DEV_DMA_OK)return 5;
    dev_video_time(edge-1);
    if(vblank_edges || dev_dma_next(&dma,0,&unit))return 5;
    dev_video_time(edge);
    if(vblank_edges!=1 || !dev_dma_next(&dma,0,&unit))return 5;
    dev_dma_complete(&dma,0,unit.channel);
    if(dev_dma_write(&dma,1,0x040000b8,4,0x90000001)!=DEV_DMA_OK)return 5;
    dev_video_time(edge);dev_video_time(edge+period-1);
    if(vblank_edges!=1 || dev_dma_next(&dma,1,&unit))return 5;
    dev_video_time(edge+period);
    if(vblank_edges!=2 || !dev_dma_next(&dma,1,&unit))return 5;
    dev_dma_complete(&dma,1,unit.channel);
    dev_video_time(edge+3*period);
    if(vblank_edges!=4 || dev_dma_next(&dma,0,&unit) || dev_dma_next(&dma,1,&unit))return 5;
    dev_video_reset();dev_video_time(edge);
    if(vblank_edges!=4)return 5;
    dev_video_shutdown();std::puts("AUTHORED_VBLANK_DMA_CLOCK_PASS");return 0;
}
// Ignore the request before the first complete picture and keep the first checkpoint as the clock advances.
static int checkpoint_capture_test() {
    constexpr uint64_t ticks_per_line = 2130;
    constexpr unsigned visible_lines = 192;
    constexpr unsigned lines_per_frame = 263;

    dev_video_reset();
    dev_video_capture_checkpoint_if_requested();
    dev_video_time(ticks_per_line * visible_lines);
    dev_video_capture_checkpoint_if_requested();
    dev_video_time(ticks_per_line * (lines_per_frame + visible_lines));
    dev_video_capture_checkpoint_if_requested();
    if (dev_video_frames() != 2 || produced != 2 || scanlines != 2 * visible_lines) {
        return 3;
    }
    dev_video_shutdown();
    return 0;
}

int main(int argc,char** argv){
    if (argc == 2 && !std::strcmp(argv[1], "checkpoint")) {
        return checkpoint_capture_test();
    }
    if(argc==2 && !std::strcmp(argv[1],"hblank-dma"))return hblank_dma_clock_test();
    if(argc==2 && !std::strcmp(argv[1],"vblank-dma"))return vblank_dma_clock_test();
    if(argc==2 && !std::strcmp(argv[1],"host-pause")){
        using Clock = std::chrono::steady_clock;
        using Seconds = std::chrono::duration<double>;
        dev_video_reset();
        const auto first_read_start = Clock::now();
        const double before = dev_elapsed_seconds();
        const auto pause_start = Clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const auto pause_end = Clock::now();
        const auto excluded = std::chrono::duration_cast<std::chrono::nanoseconds>(pause_end-pause_start);
        dev_video_exclude_host_pause(static_cast<uint64_t>(excluded.count()));
        const auto second_read_start = Clock::now();
        const double reconstructed = dev_elapsed_seconds() - before + Seconds(excluded).count();
        const auto second_read_end = Clock::now();
        // Bracket both clock reads so scheduler delays cannot invalidate the comparison.
        const double lower = Seconds(second_read_start-pause_start).count();
        const double upper = Seconds(second_read_end-first_read_start).count();
        if(reconstructed < lower-0.000001 || reconstructed > upper+0.000001)return 4;
        if(dev_video_frames()!=0 || produced || scanlines)return 4;
        dev_video_shutdown();std::puts("AUTHORED_HOST_PAUSE_CLOCK_PASS");return 0;
    }
    if(argc!=2)return 2;
    const unsigned count=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
    if(!count || count>16)return 2;
    dev_video_reset();
    /* Advance across multiple frames in one call: each must capture its own pixels. */
    dev_video_time((uint64_t(count-1)*263u+192u)*2130u);
    const unsigned expected_lines=count*192u;
    if(dev_video_frames()!=count || produced!=count || scanlines!=expected_lines)return 3;
    dev_video_shutdown();
    std::printf("AUTHORED_SCENE_PASS frames=%u scanlines=%u\n",produced,scanlines);
    return 0;
}
