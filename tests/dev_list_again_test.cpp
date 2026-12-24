// A picture without a new polygon list (runtime/dev_list_again.hpp), on the real 3D device with authored rectangles only.
// The device draws the last list again when a 3D setting changes: here the clear colour's polygon number, which shows
// nowhere. Whatever the 16:9 presentation moved must then stand exactly where it stood in the picture before.
#include "dev_geometry.h"
#include "dev_video.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s (%s, picture %d)\n",__FILE__,__LINE__,#x,scene,again);std::exit(1);}}while(0)
static const char* scene="";static int again;
extern "C" const uint8_t* dev_terrain_memory(uint32_t,unsigned){return nullptr;} // no map: no terrain preview
extern "C" void dev_fail(const char* reason){std::printf("stop: %s\n",reason);std::exit(86);}
static uint64_t frame;
static void write(uint32_t a,uint32_t v){dev_geometry_write(a,v,4);}
static void command(unsigned c,uint32_t v=0){write(0x04000400+4*c,v);}
static void settle(uint64_t line){dev_video_time(2130ull*(frame*263+line));}
static void start(){
    frame=0;dev_video_reset();dev_video_write(0,0x04000304,0x820f,2);
    command(0x10,0);command(0x15);command(0x10,2);command(0x15);command(0x10,3);command(0x15);
    write(0x04000350,0);write(0x04000354,0x7fff);command(0x60,0xbfff0000);write(0x04000060,1);
    dev_video_write(0,0x04000244,0x80,1); // texture palette, all white: the rectangles show their own colours
    for(uint32_t i=0;i<0x4000;i+=2)dev_video_write(0,0x06880000+i,0x7fff,2);
    dev_video_write(0,0x04000244,0x83,1);
    dev_video_write(0,0x04000240,0x80,1); // texture: colour 1 everywhere (0 is see-through)
    for(uint32_t i=0;i<0x1000;i+=2)dev_video_write(0,0x06800000+i,0x1111,2);
    dev_video_write(0,0x04000240,0x83,1);
    dev_video_write(0,0x04000000,0x10108,4);
}
// A rectangle in the DS screen's columns (x1, y1 exclusive), `z` at the device's depth. 16 colours, 512 x 512 texels.
static void box(int x0,int y0,int x1,int y1,int z,uint32_t colour,int u0=0,int u1=8,uint32_t pal=0){
    const auto fx=[](int x){return static_cast<uint32_t>(x*4096/128-4096)&0xffffu;};
    const auto fy=[](int y){return static_cast<uint32_t>(4096-y*4096/96)&0xffffu;};
    const uint32_t depth=static_cast<uint32_t>((z/512-0x3fff)/4)&0xffffu;
    const auto uv=[](int u,int v){return (static_cast<uint32_t>(v*16)<<16)|(static_cast<uint32_t>(u*16)&0xffffu);};
    command(0x29,0x001f00c0);command(0x2a,0x2ee00000u);command(0x2b,pal);command(0x20,colour);command(0x40,1);
    command(0x22,uv(u0,0));command(0x23,(fy(y0)<<16)|fx(x0));command(0x23,depth);
    command(0x22,uv(u0,8));command(0x23,(fy(y1)<<16)|fx(x0));command(0x23,depth);
    command(0x22,uv(u1,8));command(0x23,(fy(y1)<<16)|fx(x1));command(0x23,depth);
    command(0x22,uv(u1,0));command(0x23,(fy(y0)<<16)|fx(x1));command(0x23,depth);
    command(0x41);
}
struct Picture {std::vector<uint32_t> px;std::vector<DevUiGroup> groups;
    bool operator==(const Picture& o) const{
        return px==o.px && groups.size()==o.groups.size() && std::equal(groups.begin(),groups.end(),o.groups.begin(),[](const DevUiGroup& a,const DevUiGroup& b){
            return a.x0==b.x0 && a.y0==b.y0 && a.x1==b.x1 && a.y1==b.y1 && a.dx==b.dx;});}};
static Picture next(){ // to the end of the picture that shows the list as it now is
    settle(262);Picture p;
    for(int y=0;y<192;++y){const uint32_t* l=dev_geometry_wide_line(y);p.px.insert(p.px.end(),l,l+dev_geometry_width());}
    const DevUiGroup* g=nullptr;const unsigned n=dev_geometry_ui_groups(&g);p.groups.assign(g,g+n);
    ++frame;return p;
}
static uint32_t at(const Picture& p,int x,int y){return p.px[static_cast<size_t>(y)*342u+static_cast<size_t>(x+43)]&0xffffffu;}
static void draw_again(){write(0x04000350,static_cast<uint32_t>(1+again%60)<<24);}
template<class Scene> static Picture check(const char* name,Scene list){
    scene=name;again=0;start();
    dev_geometry_set_ui_shift(43);list();command(0x50);const Picture first=next();
    for(again=1;again<=10;++again){draw_again();CHECK(next()==first);} // no new list: the same places, ten times in a row
    list();command(0x50);CHECK(next()==first);                       // and the next list starts from what was on the screen
    // Another view meanwhile: the places are the DS's own, and come back.
    again=11;list();command(0x50);next();dev_geometry_set_ui_shift(0);draw_again();const Picture classic=next();CHECK(!(classic==first));
    again=12;draw_again();CHECK(next()==classic);
    dev_geometry_set_ui_shift(43);again=13;draw_again();CHECK(next()==first);
    dev_video_shutdown();return first;
}
int main(){
#ifdef _WIN32
    _putenv_s("IVALICE_DEV_WIDE","1");
#else
    setenv("IVALICE_DEV_WIDE","1",1);
#endif
    start();CHECK(dev_geometry_width()==342u);dev_video_shutdown();
    const Picture windows=check("edge windows",[]{
        box(0,150,100,190,70000,0x001f);box(200,150,256,190,70000,0x03e0);box(120,60,140,80,70000,0x7c00);});
    CHECK(at(windows,-43,160)!=0 && at(windows,57,160)==0 && at(windows,298,160)!=0 && at(windows,130,70)!=0);
    CHECK(windows.groups.size()==2);
    const Picture bar=check("bar",[]{box(-10,10,300,24,70000,0x001f);box(0,150,60,190,70000,0x03e0);});
    CHECK(at(bar,298,15)!=0 && at(bar,-43,15)!=0);
    const Picture map=check("menu frame",[]{
        box(-43,0,299,192,8384000,0x4210,504,508);
        box(250,6,256,186,8263168,0x001f);box(0,6,6,186,8275456,0x001f);box(6,186,250,192,8269312,0x03ff);});
    CHECK(at(map,-43,100)==at(map,298,100) && at(map,-43,100)!=at(map,0,100));
    const Picture world=check("world map",[]{
        box(-43,0,299,192,8384000,0x4210,504,512);
        box(0,0,299,192,8367616,0x03e0,0,299);box(100,100,120,120,200000,0x001f);});
    CHECK(at(world,-43,50)==at(world,100,50) && at(world,60,110)!=at(world,100,110)); // map and marker moved to the west edge
    std::printf("list again: ok\n");return 0;
}
