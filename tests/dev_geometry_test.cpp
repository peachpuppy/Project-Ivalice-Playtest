/* Authored geometry/device/frame inputs only; no game data. */
#include "dev_geometry.h"
#include "dev_video.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){std::fprintf(stderr,"geometry check failed line%d\n",__LINE__);std::exit(1);}}while(0)
// No game memory here, so the terrain preview finds no map.
extern "C" const uint8_t* dev_terrain_memory(uint32_t,unsigned){return nullptr;}
extern "C" void dev_fail(const char* reason){std::fprintf(stderr,"geometry host stop: %s\n",reason);std::exit(86);}
static void write(uint32_t a,uint32_t value){dev_geometry_write(a,value,4);}
static void command(unsigned cmd,uint32_t value=0){write(0x04000400+4*cmd,value);}
static void matrices(){command(0x10,0);command(0x15);command(0x10,2);command(0x15);command(0x10,3);command(0x15);}
static void triangle(bool texture){
    command(0x29,0x001f00c0);command(0x2a,texture?0x1c000000:0);command(0x20,texture?0x7fff:0x1f);command(0x40,0);
    command(0x22,0);command(0x23,0xf800f800);command(0x23,0);
    command(0x22,112);command(0x23,0xf8000800);command(0x23,0);
    command(0x22,112u<<16);command(0x23,0x08000000);command(0x23,0);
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
int main(int argc,char** argv){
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
