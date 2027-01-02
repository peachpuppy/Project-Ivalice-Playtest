// A picture without a new polygon list (runtime/dev_list_again.hpp), on the real 3D device with authored rectangles only.
// The device draws the last list again when a 3D setting changes: here the clear colour's polygon number, which shows
// nowhere. Whatever the 16:9 presentation moved must then stand exactly where it stood in the picture before.
#include "dev_geometry.h"
#include "dev_scene_room.hpp"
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
// A rectangle in DS columns (x1, y1 exclusive), z at device depth. Default texture has 16 colours and 512 x 512 texels.
static void box(int x0, int y0, int x1, int y1, int z, uint32_t colour, int u0 = 0, int u1 = 8,
                uint32_t palette = 0, uint32_t texture = 0x2ee00000u) {
    const auto fx=[](int x){return static_cast<uint32_t>(x*4096/128-4096)&0xffffu;};
    const auto fy=[](int y){return static_cast<uint32_t>(4096-y*4096/96)&0xffffu;};
    const uint32_t depth=static_cast<uint32_t>((z/512-0x3fff)/4)&0xffffu;
    const auto uv=[](int u,int v){return (static_cast<uint32_t>(v*16)<<16)|(static_cast<uint32_t>(u*16)&0xffffu);};
    command(0x29, 0x001f00c0);
    command(0x2a, texture);
    command(0x2b, palette);
    command(0x20, colour);
    command(0x40, 1);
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

namespace wide_video {
constexpr unsigned ds_width = 256;
constexpr unsigned width = 342;
constexpr unsigned margin = (width - ds_width) / 2;
constexpr unsigned rows = 192;
constexpr unsigned lower_screen = 1;
constexpr int menu_depth = 70000;
constexpr int world_depth = 14000000;
constexpr uint32_t red = 0x001f;
constexpr uint32_t green = 0x03e0;
constexpr uint32_t blue = 0x7c00;
constexpr uint32_t rgb = 0xffffff;

void start_lower_screen(const char* name, int mode) {
    scene = name;
    again = 0;
    start();
    constexpr uint32_t power_control = 0x04000304; // clear POWCNT1 bit 15 to put the 3D engine below
    constexpr uint32_t backdrop_colour = 0x05000000; // engine A background palette entry zero
    dev_video_write(0, power_control, 0x020f, 2);
    dev_video_write(0, backdrop_colour, 0, 2);
    dev_geometry_set_ui_shift(0);
    dev_geometry_set_presented_ui(mode);
}

void finish_picture() {
    command(0x50);
    next(); // the first VBlank starts drawing this list
    next(); // the second completes its 2D composite
}

// A small tip on the black stage stays at the outer edge only in the window. Captures keep the DS width.
void check_dialogue_tip() {
    start_lower_screen("dialogue tip", 0);
    unsigned columns = 0;
    CHECK(!dev_video_window_wide(&columns) && columns == ds_width);
    box(244, 42, 256, 60, menu_depth, red);
    finish_picture();
    CHECK(!dev_video_presented_wide(2, &columns) && columns == ds_width);
    const uint32_t* native = dev_video_presented_screen(lower_screen);
    constexpr int row = 50; // centre of the upper dialogue track
    CHECK(native && (native[row * ds_width + ds_width - 1] & rgb));
    CHECK(dev_video_presented_wide(lower_screen, &columns) == native && columns == ds_width);
    const uint32_t* window = dev_video_window_wide(&columns);
    CHECK(window && columns == width);
    for (unsigned y = 0; y < rows; ++y) {
        const auto* source = native + y * ds_width;
        const auto* destination = window + y * width;
        CHECK(std::all_of(destination, destination + 2 * margin, [](uint32_t pixel) { return !pixel; }));
        CHECK(std::equal(source, source + ds_width, destination + 2 * margin));
    }
    CHECK(dev_video_presented_wide(lower_screen, nullptr) == native);
    dev_video_shutdown();
}

// A card on a dark stage opens the wide view. Only the unit views substitute the scene under that card.
void check_scene(int mode, bool show_scene) {
    start_lower_screen("wide scene", mode);
    box(72, 72, 184, 120, menu_depth, green);
    box(80, 78, 160, 114, world_depth, blue);
    box(-40, 90, -24, 102, world_depth, red);
    box(280, 90, 296, 102, world_depth, blue);
    box(0, 126, 16, 138, world_depth, green);
    box(240, 126, 256, 138, world_depth, red);
    finish_picture();

    unsigned columns = 0;
    const uint32_t* native = dev_video_presented_screen(lower_screen);
    const uint32_t* picture = dev_video_presented_wide(lower_screen, &columns);
    CHECK(native && picture && columns == width && dev_video_presented_ui_mode() == mode);
    constexpr unsigned middle = 96;
    constexpr unsigned edges = 132;
    const auto* centre_row = picture + middle * width;
    CHECK((centre_row[margin - 32] & rgb) == 0xff0000);
    CHECK((centre_row[margin + 288] & rgb) == 0x0000ff);
    CHECK((native[middle * ds_width + 128] & 0x00ff00) != 0);
    if (show_scene) {
        CHECK((centre_row[margin + 128] & rgb) == 0x0000ff);
        CHECK(centre_row[margin + 76] == native[middle * ds_width + 76]); // the scene has a hole
    } else {
        for (unsigned y = 0; y < rows; ++y) {
            const auto* source = native + y * ds_width;
            CHECK(std::equal(source, source + ds_width, picture + y * width + margin));
        }
    }
    // Transparent wings repeat the nearest DS column.
    CHECK((native[edges * ds_width] & rgb) != (native[(edges + 1) * ds_width - 1] & rgb));
    CHECK(picture[edges * width] == native[edges * ds_width]);
    CHECK(picture[(edges + 1) * width - 1] == native[(edges + 1) * ds_width - 1]);
    const std::vector<uint32_t> saved(picture, picture + width * rows);
    const uint32_t* window = dev_video_window_wide(nullptr);
    CHECK(window && std::equal(saved.begin(), saved.end(), window));
    dev_geometry_set_presented_ui(0);
    dev_video_shutdown();
}

// The side strips and the centre of a unit view fade like the DS, in six bits. A full channel goes from 63 to 32, then
// to 33, which is 0x86 on the screen. An empty one goes from 0 to 3, which is 0x0c.
constexpr uint32_t faded_red = 0x860c0c;
constexpr uint32_t faded_blue = 0x0c0c86;
constexpr uint32_t faded_black = 0x0c0c0c;
constexpr unsigned split_column = 40;
constexpr unsigned sample_row = 96;

// A rectangle starts half a pixel into DS column 40. Only a fresh render can reveal the gap before it.
// In the narrow view the renderer still has 43 more columns on each side than the target picture.
void check_fine_columns(const uint32_t* picture, unsigned columns, bool is_bare) {
    unsigned fine_width = 0;
    unsigned fine_height = 0;
    const uint32_t* fine = dev_video_presented_scaled(picture, columns, &fine_width, &fine_height);
    const unsigned scale = dev_video_render_scale();
    if (scale == 1 || is_bare) {
        CHECK(!fine);
        return;
    }
    CHECK(fine && fine_width == columns * scale && fine_height == rows * scale);
    const unsigned offset = (columns - ds_width) / 2;
    for (unsigned y = 0; y < scale; ++y) {
        const uint32_t* row = fine + (sample_row * scale + y) * fine_width;
        for (unsigned x = 0; x < scale; ++x) {
            const unsigned column = (offset + split_column) * scale + x;
            CHECK(row[column] == (x < scale / 2 ? faded_black : faded_red));
            if (columns == width) {
                CHECK(row[(margin - 32) * scale + x] == faded_red);
                CHECK(row[(margin + 288) * scale + x] == faded_blue);
            }
        }
    }
}

void check_faded_picture(int mode) {
    start_lower_screen("faded picture", mode);
    constexpr uint32_t blend_control = 0x04000050; // BLDCNT selects the 3D background on engine A
    constexpr uint32_t blend_factor = 0x04000054; // BLDY sets the strength of this fade
    constexpr uint32_t master_brightness = 0x0400006c; // MASTER_BRIGHT acts on the result
    dev_video_write(0, blend_control, 0x00c1, 2); // darken BG0
    dev_video_write(0, blend_factor, 8, 2); // by half
    dev_video_write(0, master_brightness, 0x4001, 2); // brighten by one sixteenth

    box(72, 72, 184, 120, menu_depth, green); // a card on a dark stage opens the wide view
    box(-40, 90, -24, 102, world_depth, red);
    box(280, 90, 296, 102, world_depth, blue);
    constexpr unsigned select_matrix = 0x10;
    constexpr unsigned translate = 0x1c;
    constexpr unsigned half_pixel = 16; // 4096 position units span half the DS width
    command(select_matrix, 2); // position matrix
    command(translate, half_pixel);
    command(translate, 0);
    command(translate, 0);
    box(split_column, 90, split_column + 16, 102, world_depth, red);
    finish_picture();

    unsigned columns = 0;
    const uint32_t* picture = dev_video_window_wide(&columns);
    CHECK(picture && columns == width && dev_video_presented_ui_mode() == mode);
    const uint32_t* row = picture + sample_row * width;
    CHECK(row[margin - 32] == faded_red);
    CHECK(row[margin + 288] == faded_blue);
    CHECK(row[margin + split_column] == faded_red);
    check_fine_columns(picture, width, mode == dev_bare_scene_mode);

    std::vector<uint32_t> cropped(ds_width * rows);
    for (unsigned y = 0; y < rows; ++y) {
        std::copy_n(picture + y * width + margin, ds_width, cropped.data() + y * ds_width);
    }
    check_fine_columns(cropped.data(), ds_width, mode == dev_bare_scene_mode);
    dev_geometry_set_presented_ui(0);
    dev_video_shutdown();
}

void check_presentation() {
    constexpr int unit_info = 1;
    constexpr int dispatch = 3;
    check_dialogue_tip();
    check_scene(0, false);
    check_scene(unit_info, true);
    check_scene(dispatch, false);
    check_scene(dev_bare_scene_mode, true);
    check_scene(dev_battle_unit_mode, true);
    check_faded_picture(unit_info);
    check_faded_picture(dev_bare_scene_mode);
    check_faded_picture(dev_battle_unit_mode);
}
} // namespace wide_video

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
static void check_guest_rows(const Picture& original) {
    constexpr int ds_width = 256;
    constexpr int ds_height = 192;
    constexpr int wide_width = 342;
    constexpr int side_columns = (wide_width - ds_width) / 2;
    for (int y = 0; y < ds_height; ++y) {
        const uint32_t* row = dev_geometry_line(y);
        const uint32_t* expected = original.px.data() + y * wide_width + side_columns;
        CHECK(std::equal(row, row + ds_width, expected));
    }
}

// The same list must keep its DS pixels while the window moves the portrait and units and hides a menu.
static void check_roster_presentation() {
    constexpr int unit_info = 1;
    constexpr int plain_roster = 2;
    constexpr int dispatch = 3;
    constexpr int ui_depth = 70000;
    constexpr int unit_depth = 14000000;
    constexpr uint32_t portrait_texture = 4u << 26; // 256 colours
    constexpr uint32_t pointer_texture = (3u << 26) | (2u << 23) | (1u << 20); // 16 colours, 16 x 32
    constexpr uint32_t weather_texture = (6u << 26) | (3u << 16); // see-through colours, repeats both ways
    constexpr int mist_depth = 1310208;                           // both in front of the map, behind every window
    constexpr int rain_depth = 2659840;
    constexpr scene_room::Room room{20, 20, 0};
    constexpr int with_panel = scene_room::pack(unit_info, room);
    scene = "roster presentation";
    again = 0;
    start();
    dev_geometry_set_ui_shift(0);
    dev_geometry_set_presented_ui(0);
    box(8, 90, 28, 120, ui_depth, 0x001f, 0, 8, 0, portrait_texture);
    box(180, 30, 210, 60, ui_depth, 0x03e0); // menu
    box(100, 60, 120, 81, unit_depth, 0x7c00);
    box(104, 101, 116, 124, ui_depth, 0x03ff, 0, 8, 0, pointer_texture);
    box(140, 80, 170, 110, mist_depth, 0x7fff, 0, 8, 0, weather_texture);
    box(215, 80, 245, 110, rain_depth, 0x7fff, 0, 8, 0, weather_texture);
    command(0x50);
    const Picture original = next();
    CHECK(at(original, 18, 105) && at(original, 195, 45) && at(original, 110, 70) && at(original, 110, 110));
    CHECK(at(original, 155, 95) && at(original, 230, 95));

    const auto show = [&](int request) {
        ++again;
        dev_geometry_set_presented_ui(request);
        draw_again();
        Picture shown = next();
        CHECK(dev_geometry_presented_mode() == request);
        check_guest_rows(original);
        return shown;
    };
    const Picture panel = show(with_panel);
    CHECK(at(panel, -25, 105) == at(original, 18, 105) && !at(panel, 18, 105));
    CHECK(!at(panel, 195, 45));
    // The top unit begins at row 60. The taller panel moves it and the crystal 32 across and 22 down.
    CHECK(at(panel, 142, 92) == at(original, 110, 70) && !at(panel, 110, 70));
    CHECK(at(panel, 142, 132) == at(original, 110, 110) && !at(panel, 110, 110));
    CHECK(show(with_panel) == panel);
    // A battle's Unit Info lies over the field, so nothing of the field moves. Its picture is drawn on another thread
    // than the map's, and must be the same.
    const Picture battle = show(dev_battle_unit_mode);
    CHECK(at(battle, -25, 105) == at(original, 18, 105) && !at(battle, 18, 105) && !at(battle, 195, 45));
    CHECK(at(battle, 110, 70) == at(original, 110, 70) && at(battle, 110, 110) == at(original, 110, 110));
    // Mist and rain belong to the field.
    CHECK(at(battle, 155, 95) == at(original, 155, 95) && at(battle, 230, 95) == at(original, 230, 95));
    CHECK(show(dev_battle_unit_mode) == battle);
    const Picture roster = show(plain_roster);
    CHECK(at(roster, -25, 105) && !at(roster, 18, 105) && at(roster, 195, 45) && at(roster, 110, 70));
    const Picture board = show(dispatch);
    CHECK(!at(board, -25, 105) && !at(board, 18, 105) && !at(board, 195, 45) && !at(board, 110, 110));
    CHECK(at(board, 110, 70));
    CHECK(show(dev_bare_scene_mode) == board);
    CHECK(show(0) == original);
    dev_video_shutdown();
}

// With no portrait or HP card to move, the plain roster uses the game's rows and still answers the request.
static void check_unchanged_roster() {
    constexpr int unit_info = 1;
    constexpr int plain_roster = 2;
    constexpr int ui_depth = 70000;
    scene = "unchanged roster";
    again = 0;
    start();
    dev_geometry_set_ui_shift(0);
    dev_geometry_set_presented_ui(unit_info);
    box(180, 30, 210, 60, ui_depth, 0x03e0);
    command(0x50);
    CHECK(!at(next(), 195, 45));
    dev_geometry_set_presented_ui(plain_roster);
    ++again;
    draw_again();
    CHECK(at(next(), 195, 45));
    CHECK(dev_geometry_presented_mode() == plain_roster);
    dev_geometry_set_presented_ui(0);
    dev_video_shutdown();
}

int main(){
#ifdef _WIN32
    _putenv_s("IVALICE_DEV_WIDE","1");
    _putenv_s("IVALICE_DEV_WIDE_GATE", "1");
    _putenv_s("IVALICE_DEV_LAYOUT", "single-hud");
#else
    setenv("IVALICE_DEV_WIDE","1",1);
    setenv("IVALICE_DEV_WIDE_GATE", "1", 1);
    setenv("IVALICE_DEV_LAYOUT", "single-hud", 1);
#endif
    wide_video::check_presentation();
    start();CHECK(dev_geometry_width()==342u);dev_video_shutdown();
    check_roster_presentation();
    check_unchanged_roster();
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
