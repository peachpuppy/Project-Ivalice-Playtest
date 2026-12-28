/* Authored geometry/device/frame inputs only; no game data. */
#include "dev_geometry.h"
#include "dev_video.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){std::fprintf(stderr,"geometry check failed line%d\n",__LINE__);std::exit(1);}}while(0)
// No game memory here, so the terrain preview finds no map.
extern "C" const uint8_t* dev_terrain_memory(uint32_t,unsigned){return nullptr;}
extern "C" void dev_fail(const char* reason){std::fprintf(stderr,"geometry host stop: %s\n",reason);std::exit(86);}
static void write(uint32_t a,uint32_t value){dev_geometry_write(a,value,4);}
static void command(unsigned cmd,uint32_t value=0){write(0x04000400+4*cmd,value);}
static void matrices(){command(0x10,0);command(0x15);command(0x10,2);command(0x15);command(0x10,3);command(0x15);}
static void triangle(bool texture, int16_t depth = 0) {
    command(0x29,0x001f00c0);command(0x2a,texture?0x1c000000:0);command(0x20,texture?0x7fff:0x1f);command(0x40,0);
    command(0x22, 0);
    command(0x23, 0xf800f800);
    command(0x23, static_cast<uint16_t>(depth));
    command(0x22, 112);
    command(0x23, 0xf8000800);
    command(0x23, static_cast<uint16_t>(depth));
    command(0x22, 112u << 16);
    command(0x23, 0x08000000);
    command(0x23, static_cast<uint16_t>(depth));
    command(0x41);command(0x50,0);
}
static void setup(){
    dev_video_reset();dev_video_write(0,0x04000304,0x820f,2);matrices();
    write(0x04000350,0);write(0x04000354,0x7fff);command(0x60,0xbfff0000);
    dev_video_write(0,0x05000000,0x03e0,2);dev_video_write(0,0x04000000,0x10108,4);
}
static void texture(uint16_t color){
    dev_video_write(0,0x04000240,0x80,1);
    for(unsigned i=0;i<64;++i)dev_video_write(0,0x06800000+2*i,color,2);
    dev_video_write(0,0x04000240,0x83,1);
}

// The picture at line 215 must use the final texture, even if the worker started at VBlank.
static void check_raster_timing() {
    constexpr uint64_t ticks_per_line = 2130;
    constexpr uint64_t lines_per_picture = 263;
    constexpr uint64_t vblank_line = 192;
    constexpr uint64_t render_line = 215;
    constexpr uint32_t display_control_3d = 0x04000060; // Bit 0 enables texture mapping on this device.
    constexpr uint16_t opaque_red = 0x801f;
    constexpr uint16_t opaque_blue = 0xfc00;
    constexpr uint32_t red_pixel = 0x1f00003f;
    constexpr uint32_t blue_pixel = 0x1f3f0000;

    setup();
    write(display_control_3d, 1);
    texture(opaque_red);
    uint64_t first_line = 0;
    const auto draw_picture = [&](uint16_t replacement, uint32_t expected_pixel) {
        triangle(true);
        dev_video_time(ticks_per_line * (first_line + vblank_line));
        if (replacement) {
            texture(replacement);
        }
        dev_video_time(ticks_per_line * (first_line + render_line));
        CHECK(dev_geometry_line(96)[128] == expected_pixel); // centre of the triangle
        first_line += lines_per_picture;
    };
    draw_picture(0, red_pixel); // no remap
    draw_picture(opaque_red, red_pixel); // remap, same bytes
    draw_picture(opaque_blue, blue_pixel); // remap, new bytes
    dev_video_shutdown();
}

// A rectangle hides only a fully enclosed display. Frame ranges can hide the display after the rectangle is cleared.
static void check_hidden_ui() {
    constexpr uint64_t ticks_per_line = 2130;
    constexpr uint64_t lines_per_picture = 263;
    constexpr uint64_t render_line = 215;
    constexpr uint32_t red_pixel = 0x1f00003f;
    // Identity projection, with one unit equal to 4096. This puts the display in front of the world.
    constexpr int16_t display_depth = -3072;
    constexpr int16_t second_display_depth = -3200; // change the polygon so the renderer cannot reuse the last frame
    constexpr int16_t world_depth = 0;
    // The triangle extends from x=64 to the start of column 192, and from y=48 to the start of row 144.
    constexpr int exact_box[] = {64, 48, 191, 143};
    constexpr int short_box[] = {64, 48, 190, 143};

    setup();
    uint64_t first_line = 0;
    const auto centre_pixel = [&](int16_t depth) {
        triangle(false, depth);
        dev_video_time(ticks_per_line * (first_line + render_line));
        first_line += lines_per_picture;
        return dev_geometry_line(96)[128];
    };
    dev_geometry_set_hidden_ui(short_box, 1);
    CHECK(centre_pixel(display_depth) == red_pixel);
    dev_geometry_set_hidden_ui(exact_box, 1);
    CHECK(centre_pixel(world_depth) == red_pixel);
    CHECK((centre_pixel(display_depth) >> 24) == 0);
    dev_geometry_set_hidden_ui(nullptr, 0);
    CHECK(centre_pixel(second_display_depth) == red_pixel);

    // check_dev_geometry.py asks for pictures 5 and 7 only.
    CHECK((centre_pixel(display_depth) >> 24) == 0);
    CHECK(centre_pixel(second_display_depth) == red_pixel);
    CHECK((centre_pixel(display_depth) >> 24) == 0);
    dev_video_shutdown();
}

int main(int argc,char** argv){
    if (argc == 2 && std::strcmp(argv[1], "--hidden-ui") == 0) {
        check_hidden_ui();
        return 0;
    }
    if (argc == 2 && std::strcmp(argv[1], "--raster") == 0) {
        check_raster_timing();
        return 0;
    }
    CHECK(dev_set_wall_seconds(0) && dev_wall_seconds()==5.0);
    CHECK(dev_set_wall_seconds(1) && dev_wall_seconds()==1.0);
    CHECK(dev_set_wall_seconds(360) && dev_wall_seconds()==360.0);
    CHECK(dev_set_wall_seconds(600) && dev_wall_seconds()==600.0);
    CHECK(dev_set_wall_seconds(720) && dev_wall_seconds()==720.0);
    CHECK(dev_set_wall_seconds(900) && dev_wall_seconds()==900.0);
    CHECK(dev_set_wall_seconds(1800) && dev_wall_seconds()==1800.0);
    CHECK(dev_set_wall_seconds(7200) && dev_wall_seconds()==7200.0);
    CHECK(!dev_set_wall_seconds(7201) && dev_wall_seconds()==7200.0);
    CHECK(!dev_set_wall_seconds(UINT32_MAX) && dev_wall_seconds()==7200.0);
    CHECK(dev_set_wall_seconds(0) && dev_wall_seconds()==5.0);
    CHECK(dev_geometry_enabled());setup();
    write(0x04000600,1u<<30);CHECK(dev_geometry_irq()==1u<<21);write(0x04000600,0);CHECK(!dev_geometry_irq());
    dev_video_time(1000);CHECK(!(dev_geometry_read(0x04000600,4)&(1u<<27)));
    CHECK(dev_geometry_read(0x04000640,4)==4096 && dev_geometry_read(0x0400067c,4)==4096);
    command(0x10,2);command(0x11);command(0x1c,4096);command(0x1c,8192);command(0x1c,0xfffff000u);
    dev_video_time(2000);CHECK((dev_geometry_read(0x04000600,4)&0x1f00)==0x100);
    CHECK(dev_geometry_read(0x04000670,4)==4096 && dev_geometry_read(0x04000674,4)==8192 && dev_geometry_read(0x04000678,4)==0xfffff000u);
    command(0x12,1);dev_video_time(3000);CHECK(dev_geometry_read(0x04000670,4)==0);
    /* Packed mode/identity continuation and real FIFO full/unstall behavior. */
    write(0x04000400,0x00001510);write(0x04000400,0);dev_video_time(4000);
    CHECK(dev_geometry_read(0x04000640,4)==4096);
    for(unsigned i=0;i<90;++i)write(0x04000400,0x00151515);
    CHECK(dev_geometry_stalled());CHECK(!dev_geometry_dma_ready());
    dev_video_time(20000);CHECK(!dev_geometry_stalled());CHECK(dev_geometry_dma_ready());
    dev_video_shutdown();setup();triangle(false);
    dev_video_time(2130ull*(263+192));CHECK(dev_geometry_polygons()==1);
    CHECK(dev_geometry_line(96)[128]==0x1f00003f);CHECK((dev_geometry_line(10)[10]>>24)==0);
    if(argc>1)dev_video_capture_presented(argv[1]);
    if(argc>2)dev_video_capture_step_pair(argv[2]);
    if(argc>4){
        // Put the 3D engine on the lower screen for the widescreen capture case.
        dev_video_write(0,0x04000304,0x020f,2);
        dev_video_time(2130ull*(526+192));
        dev_video_capture_presented(argv[3]);
        dev_video_capture_step_pair(argv[4]);
    }
    dev_video_shutdown();setup();write(0x04000060,1);texture(0x801f);triangle(true);
    dev_video_time(2130ull*(263+192));CHECK(dev_geometry_line(96)[128]==0x1f00003f);
    texture(0xfc00);triangle(true);dev_video_time(2130ull*(526+192));
    CHECK(dev_geometry_line(96)[128]==0x1f3f0000);
    /* Capture-only3D source goes through the shared software scanline. */
    dev_video_write(0,0x04000241,0x80,1);dev_video_write(0,0x04000064,0x81310000,4);
    dev_video_time(2130ull*(789+192));
    CHECK(dev_video_read(0,0x06820000+2*(96*256+128),2)==0xfc00);
    dev_video_shutdown();std::printf("GEOMETRY_PASS checks=%u\n",checks);return 0;
}
